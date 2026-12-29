#pragma once

#include <cstdint>
#include <vector>

#include "typed_networks.h"

#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/components/wifi/wifi_component.h"
#include "esphome/core/component.h"
#include "esphome/core/preferences.h"

namespace esphome::setup_wifi {

/// Python reserves this many places in ESPHome's list, plus one for the current network.
static constexpr size_t MAX_TYPED_NETWORKS = 10;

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
  void load_networks_();
  void check_networks_();
  /// Records the network the device is connected through. False when it was already the current one.
  bool remember_(const wifi::SavedWifiSettings &joined);
  bool is_compiled_(const wifi::SavedWifiSettings &network) const;
  bool in_use_() const;
  void use_known_networks_();

  text_sensor::TextSensor *network_sensor_{nullptr};
  std::vector<wifi::WiFiAP> compiled_;
  TypedNetworks<wifi::SavedWifiSettings, MAX_TYPED_NETWORKS> typed_{};
  /// The last network that worked, typed or compiled in.
  wifi::SavedWifiSettings current_{};
  /// Typed now, and alone in ESPHome's list until it connects or its time ends.
  wifi::SavedWifiSettings trial_{};
  wifi::SavedWifiSettings first_known_{};
  ESPPreferenceObject typed_slot_;
  ESPPreferenceObject current_slot_;
  ESPPreferenceObject untried_slot_;
  size_t known_count_{0};
  uint32_t trial_started_{0};
  bool trying_{false};
  bool open_with_password_{false};
};

}  // namespace esphome::setup_wifi
