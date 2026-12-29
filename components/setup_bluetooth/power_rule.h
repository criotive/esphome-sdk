#pragma once

#include <cstdint>

namespace esphome::setup_bluetooth {

/// When Bluetooth is on: while the device has no Wi-Fi, and never without a local password.
class PowerRule {
 public:
  /// As long as the setup Wi-Fi waits.
  static constexpr uint32_t OFFLINE_MS = 30000;
  /// The page reads the answer meanwhile.
  static constexpr uint32_t ONLINE_MS = 12000;

  /// At boot. Without a network there is nothing to wait for.
  void start(bool has_network, uint32_t now) {
    this->on_ = !has_network;
    this->since_ = now;
  }

  bool is_on(bool connected, bool has_password, uint32_t now) {
    if (connected != this->connected_) {
      this->connected_ = connected;
      this->since_ = now;
    }
    if (now - this->since_ >= (connected ? ONLINE_MS : OFFLINE_MS))
      this->on_ = !connected;
    return this->on_ && has_password;
  }

 protected:
  bool on_{false};
  bool connected_{false};
  uint32_t since_{0};
};

}  // namespace esphome::setup_bluetooth
