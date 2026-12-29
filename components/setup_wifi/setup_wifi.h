#pragma once

#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/components/wifi/wifi_component.h"
#include "esphome/core/component.h"
#include "esphome/core/preferences.h"

namespace esphome::setup_wifi {

class SetupWifi : public Component {
 public:
  void set_network_sensor(text_sensor::TextSensor *sensor) { this->network_sensor_ = sensor; }

  /// A random password for this boot. Called from the generated code, so it also holds in safe mode.
  void lock();

  void setup() override;
  void dump_config() override;
  /// Just before Wi-Fi starts.
  float get_setup_priority() const override { return setup_priority::WIFI + 1.0f; }

 protected:
  void open_();
  void name_network_();
  void use_typed_network_();
  void keep_typed_network_();

  text_sensor::TextSensor *network_sensor_{nullptr};
  /// Where ESPHome keeps a typed network when none is compiled in; the same for every build.
  ESPPreferenceObject typed_;
  /// Where it keeps one when networks are compiled in; different in every build.
  ESPPreferenceObject typed_in_this_build_;
  bool open_with_password_{false};
};

}  // namespace esphome::setup_wifi
