#pragma once

#include <cstdint>
#include <span>

#include "password_key.h"
#include "power_rule.h"
#include "wifi_permission.h"

#include "esphome/components/esp32_ble_server/ble_characteristic.h"
#include "esphome/components/esp32_ble_server/ble_service.h"
#include "esphome/components/setup_wifi/networks.h"
#include "esphome/core/component.h"

namespace esphome::setup_bluetooth {

class SetupBluetooth : public Component {
 public:
  SetupBluetooth();

  void setup() override;
  void loop() override;
  void dump_config() override;
  /// Wi-Fi has loaded its networks by then.
  float get_setup_priority() const override { return setup_priority::AFTER_WIFI; }

 protected:
  void create_services_();
  /// Once a second: turns Bluetooth on or off, and follows the Wi-Fi being tried.
  void check_();
  bool has_memory_();
  void prepare_key_();
  void advertise_();

  void on_connect_(uint16_t connection);
  void on_disconnect_(uint16_t connection);
  void take_proof_(std::span<const uint8_t> piece, uint16_t connection);
  void take_wifi_(std::span<const uint8_t> piece, uint16_t connection);
  void follow_wifi_();
  void show_challenge_();
  void show_lock_();

  PowerRule power_;
  PasswordKey key_;
  WifiPermission permission_;
  bool wanted_{false};
  bool ready_{false};
  bool low_memory_{false};
  uint32_t memory_checked_at_{0};
  uint32_t visit_since_{0};

  /// The Wi-Fi being tried, and whether who sent it is still connected.
  setup_wifi::Network target_{};
  bool trying_{false};
  bool answers_{false};
  uint16_t sender_{0};
  uint32_t tried_at_{0};

  esp32_ble_server::BLEService *improv_{nullptr};
  esp32_ble_server::BLECharacteristic *state_{nullptr};
  esp32_ble_server::BLECharacteristic *error_{nullptr};
  esp32_ble_server::BLECharacteristic *answer_{nullptr};
  esp32_ble_server::BLEService *password_proof_{nullptr};
  esp32_ble_server::BLECharacteristic *challenge_{nullptr};
  esp32_ble_server::BLECharacteristic *result_{nullptr};
};

}  // namespace esphome::setup_bluetooth
