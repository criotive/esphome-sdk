#pragma once

#include <cstdint>
#include <vector>

#include "networks.h"
#include "wifi_change.h"

#include "esphome/components/json/json_util.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/components/wifi/wifi_component.h"
#include "esphome/core/component.h"
#include "esphome/core/defines.h"
#include "esphome/core/preferences.h"

#ifdef USE_OTA_STATE_LISTENER
#include "esphome/components/ota/ota_backend.h"
#endif

namespace esphome::setup_wifi {

class SetupWifi : public Component
#ifdef USE_OTA_STATE_LISTENER
    ,
                  public ota::OTAGlobalStateListener
#endif
{
 public:
  void set_network_sensor(text_sensor::TextSensor *sensor) { this->network_sensor_ = sensor; }
  void set_networks_version_sensor(sensor::Sensor *sensor) { this->version_sensor_ = sensor; }
  void set_change_sensor(sensor::Sensor *sensor) { this->change_sensor_ = sensor; }
  void set_bluetooth_sensor(sensor::Sensor *sensor) { this->bluetooth_sensor_ = sensor; }

  /// A random password for this boot. Called from the generated code, so it also holds in safe mode.
  void lock();

  void setup() override;
  void dump_config() override;
  /// Just before Wi-Fi starts.
  float get_setup_priority() const override { return setup_priority::WIFI + 1.0f; }

  /// The platform's `wifi_networks` and `wifi_switch`. `updating`: an update is about to start.
  void on_command(JsonObjectConst command, bool updating);

  /// A network sent over Bluetooth. Tried alone, and recorded once the device joins it, as any typed one.
  void try_network(const Network &network);
  bool is_joined(const Network &network) const;
  /// It did not connect: the networks known before come back now, not at the end of its time.
  void restore_networks(const Network &tried);

#ifdef USE_OTA_STATE_LISTENER
  void on_ota_global_state(ota::OTAState state, float progress, uint8_t error, ota::OTAComponent *component) override;
#endif

 protected:
  void open_();
  void name_network_();

  void load_networks_();
  void load_saved_();
  void take_list_(JsonObjectConst command);
  void change_network_(JsonObjectConst command, bool updating);

  void check_networks_();
  /// False when no change is running, or somebody typed another network meanwhile.
  bool follow_change_();
  void end_change_(ChangeResult result);
  void store_change_();
  bool is_updating_() const;

  /// Records the network the device is connected to.
  void remember_connection_();
  void store_networks_();
  /// ESPHome leaves a network that was just typed alone in its list. Empty when it holds ours.
  Network typed_now_() const;
  bool is_loaded_() const;
  wifi::WiFiAP to_ap_(const Network &network) const;
  std::vector<wifi::WiFiAP> known_aps_() const;
  void use_known_networks_();
  /// The same, giving up on an attempt under way.
  void return_to_known_networks_();
  void next_passwords_();

  text_sensor::TextSensor *network_sensor_{nullptr};
  sensor::Sensor *version_sensor_{nullptr};
  sensor::Sensor *change_sensor_{nullptr};
  sensor::Sensor *bluetooth_sensor_{nullptr};

  std::vector<wifi::WiFiAP> compiled_;
  DeviceNetworks networks_;
  uint32_t saved_version_{0};
  uint32_t record_crc_{0};
  ESPPreferenceObject saved_slot_;
  ESPPreferenceObject typed_slot_;
  ESPPreferenceObject current_slot_;
  ESPPreferenceObject untried_slot_;
  ESPPreferenceObject change_slot_;

  TypedTrial trial_;
  WifiChange change_;
  Network target_{};
  bool target_typed_{false};
  uint32_t mqtt_connections_{0};
  uint32_t connections_before_{0};

  /// What we last put in ESPHome's list.
  size_t loaded_count_{0};
  Network loaded_first_{};
  uint32_t loaded_at_{0};
  size_t turn_{0};
  bool takes_turns_{false};
  /// The networks changed since then. ESPHome's list waits for the connection to end.
  bool stale_{false};

  uint32_t update_seen_at_{0};
  bool update_seen_{false};
  bool open_with_password_{false};
};

extern SetupWifi *global_setup_wifi;  // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

}  // namespace esphome::setup_wifi
