#pragma once

#include "config.h"
#include "esphome/core/component.h"
#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/text_sensor/text_sensor.h"

namespace esphome::http_request { class HttpRequestUpdate; }

namespace esphome::midea_aux_guard {

struct Readings {
  uint64_t id;
  binary_sensor::BinarySensor *power{}, *aux{};
  sensor::Sensor *room{}, *target{};
  text_sensor::TextSensor *last{};
  int64_t published_at{-1};
  bool online{false};
};

class Guard final : public PollingComponent {
 public:
  void setup() override;
  void update() override;
  float get_setup_priority() const override { return setup_priority::AFTER_WIFI; }
  void add_device(uint64_t id, const uint8_t *pairs, size_t count);
  void set_online(sensor::Sensor *value) { online_ = value; }
  void set_confirmed_shutoffs(sensor::Sensor *value) { confirmed_ = value; }
  void set_power(uint64_t id, binary_sensor::BinarySensor *s) { readings_(id).power = s; }
  void set_aux_heating(uint64_t id, binary_sensor::BinarySensor *s) { readings_(id).aux = s; }
  void set_room_temperature(uint64_t id, sensor::Sensor *s) { readings_(id).room = s; }
  void set_target_temperature(uint64_t id, sensor::Sensor *s) { readings_(id).target = s; }
  void set_last_aux_off(uint64_t id, text_sensor::TextSensor *s) { readings_(id).last = s; }
#ifdef USE_AUX_GUARD_DASHBOARD
  void set_firmware_update(http_request::HttpRequestUpdate *value) { firmware_update_ = value; }
  void tap_boot();
  void run_update(int64_t epoch);
  void open_enrollment();
  void rescan();
  bool configure_wifi(const std::string &ssid, const std::string &password);
  void prepare_storage();
  void boot_pressed();
  void hold_three_seconds();
  void erase_credentials();
  void restart_after_save();
#endif

 private:
#ifdef USE_AUX_GUARD_DASHBOARD
  http_request::HttpRequestUpdate *firmware_update_{nullptr};
  void start_dashboard_();
  void allow_upload();
#endif
  Readings &readings_(uint64_t id);
  sensor::Sensor *online_{nullptr};
  sensor::Sensor *confirmed_{nullptr};
  std::vector<Readings> entities_;
  // Immutable once the worker tasks hold pointers into this vector.
  std::vector<Appliance> appliances_;
};

}  // namespace esphome::midea_aux_guard
