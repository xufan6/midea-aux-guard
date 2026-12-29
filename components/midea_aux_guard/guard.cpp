#include "guard.h"
#include "guard_storage.h"
#include "esphome/core/defines.h"
#include "esphome/core/log.h"

#ifdef USE_AUX_GUARD_STANDALONE
void start_aux_services();
#else
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "psa/crypto.h"

namespace {
// Profiles outlive all worker tasks. Only the standalone UI writes the record.
std::vector<Appliance> profiles;

void link_changed(void *, esp_event_base_t base, int32_t id, void *data) {
  if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
    const auto &lease = static_cast<ip_event_got_ip_t *>(data)->ip_info;
    ::network.connected(lease.ip.addr, lease.netmask.addr);
  } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
    ::network.disconnected();
  }
}
}  // namespace
#endif

namespace esphome::midea_aux_guard {

void Guard::setup() {
#ifdef USE_AUX_GUARD_STANDALONE
  start_aux_services();
#else
  if (psa_crypto_init() != PSA_SUCCESS || !read_appliances(load_setup().devices, profiles)) {
    mark_failed(LOG_STR("Provision AC profiles before starting the guard"));
    return;
  }
  if (esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, link_changed, nullptr) != ESP_OK ||
      esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, link_changed, nullptr) != ESP_OK) {
    mark_failed(LOG_STR("Cannot monitor Wi-Fi"));
    return;
  }
  // Wi-Fi may already have a DHCP lease by the time ESPHome runs setup().
  auto *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
  ip_event_got_ip_t current{};
  if (sta && esp_netif_is_netif_up(sta) && esp_netif_get_ip_info(sta, &current.ip_info) == ESP_OK &&
      current.ip_info.ip.addr)
    link_changed(nullptr, IP_EVENT, IP_EVENT_STA_GOT_IP, &current);
  start_midea(profiles);
#endif
  update();
}

void Guard::update() {
  if (online_) online_->publish_state(controller_stats.online.load());
  if (confirmed_) confirmed_->publish_state(controller_stats.aux_off.load());
}

}  // namespace esphome::midea_aux_guard
