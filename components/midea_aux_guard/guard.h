#pragma once

#include "esphome/core/component.h"
#include "esphome/components/sensor/sensor.h"

namespace esphome::midea_aux_guard {

class Guard : public PollingComponent {
 public:
  void setup() override;
  void update() override;
  float get_setup_priority() const override { return setup_priority::AFTER_WIFI; }
  void set_online(sensor::Sensor *value) { online_ = value; }
  void set_confirmed_shutoffs(sensor::Sensor *value) { confirmed_ = value; }

 protected:
  sensor::Sensor *online_{nullptr};
  sensor::Sensor *confirmed_{nullptr};
};

}  // namespace esphome::midea_aux_guard
