#include "guard.h"
#include "ac_activity.h"
#include "esphome/core/log.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_pm.h"
#include "esp_wifi.h"
#include "psa/crypto.h"
#include <cmath>
#include <cstring>
#include <cstdio>

namespace esphome::midea_aux_guard {

static void link_changed(void *, esp_event_base_t base, int32_t id, void *data) {
  if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
    const auto &lease = static_cast<ip_event_got_ip_t *>(data)->ip_info;
    ::network.connected(lease.ip.addr, lease.netmask.addr);
  } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
    ::network.disconnected(static_cast<wifi_event_sta_disconnected_t *>(data)->reason);
  } else if (base == IP_EVENT && id == IP_EVENT_STA_LOST_IP) {
    ::network.disconnected();
  }
}

void Guard::add_device(uint64_t id, const uint8_t *pairs, size_t count) {
  auto &ac = appliances_.emplace_back();
  ac.id = id;
  for (size_t i = 0; i < count; ++i) {
    auto &pair = ac.credentials.emplace_back();
    std::memcpy(pair.token.data(), pairs, pair.token.size());
    pairs += pair.token.size();
    std::memcpy(pair.key.data(), pairs, pair.key.size());
    pairs += pair.key.size();
  }
}

Readings &Guard::readings_(uint64_t id) {
  for (auto &item : entities_)
    if (item.id == id) return item;
  return entities_.emplace_back(Readings{id});
}

void Guard::setup() {
  if (psa_crypto_init() != PSA_SUCCESS) {
    mark_failed(LOG_STR("Cannot initialize device sessions"));
    return;
  }
#if CONFIG_PM_ENABLE && CONFIG_FREERTOS_USE_TICKLESS_IDLE && CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ_80
  esp_pm_config_t power{.max_freq_mhz = 80, .min_freq_mhz = 40, .light_sleep_enable = true};
  if (esp_pm_configure(&power) != ESP_OK) {
    ESP_LOGW("aux_guard", "Automatic light sleep unavailable");
  }
#endif
  if (esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, link_changed, nullptr) != ESP_OK ||
      esp_event_handler_register(IP_EVENT, IP_EVENT_STA_LOST_IP, link_changed, nullptr) != ESP_OK ||
      esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, link_changed, nullptr) != ESP_OK) {
    mark_failed(LOG_STR("Cannot monitor Wi-Fi"));
    return;
  }
  auto *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
  ip_event_got_ip_t current{};
  if (sta && esp_netif_is_netif_up(sta) && esp_netif_get_ip_info(sta, &current.ip_info) == ESP_OK &&
      current.ip_info.ip.addr)
    link_changed(nullptr, IP_EVENT, IP_EVENT_STA_GOT_IP, &current);
#ifdef USE_AUX_GUARD_DASHBOARD
  start_dashboard_();
#endif
  for (auto &item : entities_)
    if (item.last) item.last->publish_state("None since boot");
  start_midea(appliances_);
  update();
}

static void publish(sensor::Sensor *entity, float value) {
  if (entity && (!entity->has_state() || entity->state != value) &&
      !(entity->has_state() && std::isnan(entity->state) && std::isnan(value)))
    entity->publish_state(value);
}

void Guard::update() {
  publish(online_, controller_stats.online.load());
  publish(confirmed_, controller_stats.aux_off.load());
  for (auto &item : entities_) {
    for (size_t i = 0; i < appliances_.size(); ++i) {
      if (appliances_[i].id != item.id) continue;
      const AcActivity state = ac_activity(i);
      if (item.last && state.last_aux >= 0 && state.last_aux != item.published_at) {
        char text[56];
        std::snprintf(text, sizeof(text), "Boot + %lld s", static_cast<long long>(state.last_aux));
        item.last->publish_state(text);
        item.published_at = state.last_aux;
      }
      if (state.online) {
        if (item.power) item.power->publish_state(state.power);
        if (item.aux) item.aux->publish_state(state.aux);
        publish(item.room, state.room ? *state.room / 10.0f : NAN);
        publish(item.target, state.target / 10.0f);
      } else if (item.online) {
        if (item.power) item.power->invalidate_state();
        if (item.aux) item.aux->invalidate_state();
        publish(item.room, NAN);
        publish(item.target, NAN);
      }
      item.online = state.online;
      break;
    }
  }
}
}  // namespace esphome::midea_aux_guard
