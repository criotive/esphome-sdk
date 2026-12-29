#pragma once

#include <cstdint>

namespace esphome::setup_wifi {

/// As the platform reads them.
enum ChangeResult : uint32_t {
  CHANGE_RUNNING = 0,
  CHANGE_WORKED = 1,
  CHANGE_NOT_CONNECTED = 2,
  CHANGE_PLATFORM_NOT_REACHED = 3,
  CHANGE_REFUSED = 4,
};

/// The highest number the device saw and how it ended. Stored as it is in memory.
struct LastChange {
  uint32_t operation;
  uint32_t result;
};

enum class ChangeAnswer { IGNORED, REPEATED, REFUSED, STARTED };

/// One change of network ordered by the platform, from the command to its result. It knows no Wi-Fi: its
/// owner says what happened, and goes back to the networks known before when the result is not WORKED.
class WifiChange {
 public:
  static constexpr uint32_t CONNECT_MS = 30000;
  static constexpr uint32_t REACH_MS = 60000;
  /// Two networks of one router can leave the MQTT connection standing. Past three keep-alives it is real.
  static constexpr uint32_t SURVIVED_MS = 45000;
  /// The platform's own limit. Number and result travel in one float, exact up to 16.7 million.
  static constexpr uint32_t MAX_OPERATION = 1000000;

  /// What was stored. True when a restart interrupted a change: it did not connect, and that must be stored.
  bool restore(const LastChange &stored) {
    this->last_ = stored;
    if (stored.operation == 0 || stored.result != CHANGE_RUNNING)
      return false;
    this->last_.result = CHANGE_NOT_CONNECTED;
    return true;
  }

  /// A number at or below the last one is a repeated delivery. One that comes during a change is refused,
  /// and the change goes on, but its result is no longer reported: the platform waits only for the highest number.
  ChangeAnswer ask(uint32_t operation, bool possible, uint32_t now) {
    if (operation == 0 || operation > MAX_OPERATION)
      return ChangeAnswer::IGNORED;
    if (operation <= this->last_.operation)
      return ChangeAnswer::REPEATED;
    this->last_ = {operation, CHANGE_REFUSED};
    if (!possible || this->running())
      return ChangeAnswer::REFUSED;
    this->last_.result = CHANGE_RUNNING;
    this->running_ = operation;
    this->since_ = now;
    this->joined_ = false;
    return ChangeAnswer::STARTED;
  }

  /// `online`: MQTT is connected. `reconnected`: it connected after the change started.
  ChangeResult step(bool joined, bool online, bool reconnected, uint32_t now) {
    if (joined && !this->joined_) {
      this->joined_ = true;
      this->since_ = now;
    }
    const uint32_t elapsed = now - this->since_;
    if (joined && online && (reconnected || elapsed >= SURVIVED_MS))
      return this->end(CHANGE_WORKED);
    if (elapsed < (this->joined_ ? REACH_MS : CONNECT_MS))
      return CHANGE_RUNNING;
    return this->end(this->joined_ ? CHANGE_PLATFORM_NOT_REACHED : CHANGE_NOT_CONNECTED);
  }

  ChangeResult end(ChangeResult result) {
    if (this->last_.operation == this->running_)
      this->last_.result = result;
    this->running_ = 0;
    return result;
  }

  bool running() const { return this->running_ != 0; }
  const LastChange &last() const { return this->last_; }
  /// Number and result in one value: 71 is change 7, worked.
  uint32_t report() const { return this->last_.operation * 10 + this->last_.result; }

 protected:
  LastChange last_{};
  uint32_t running_{0};
  uint32_t since_{0};
  bool joined_{false};
};

}  // namespace esphome::setup_wifi
