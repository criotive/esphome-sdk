#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "esphome/components/sensor/sensor.h"
#include "esphome/core/component.h"
#include "esphome/core/preferences.h"

namespace esphome::local_password {

static constexpr size_t MIN_PASSWORD_LENGTH = 8;
static constexpr size_t MAX_PASSWORD_LENGTH = 64;

/// Printable ASCII without spaces, within the length bounds.
bool is_valid_password(const char *password, size_t length);

class LocalPassword : public Component {
 public:
  void set_generation_sensor(sensor::Sensor *sensor) { this->generation_sensor_ = sensor; }

  void setup() override;
  void dump_config() override;
  /// After ciotcfg (BUS) reads the record, before the setup Wi-Fi and the dashboard use the password.
  float get_setup_priority() const override { return setup_priority::DATA; }

  /// The password in use, or nullptr when there is none. A returned pointer stays valid forever.
  const char *password() const { return this->password_.load(); }
  uint32_t generation() const { return this->generation_; }

  /// Runs on the main loop after a pushed password replaces the one in use.
  void add_on_change_callback(std::function<void()> &&callback) { this->callbacks_.push_back(std::move(callback)); }

  /// A pushed password; kept in NVS against the current record. False when it is not valid.
  bool apply_pushed(const std::string &password, int32_t generation);

 protected:
  /// Its size is the NVS record's: changing it loses the password devices already hold.
  struct Stored {
    uint32_t record_crc;
    uint32_t generation;
    char password[MAX_PASSWORD_LENGTH + 1];
  };

  void use_(const char *password, size_t length, uint32_t generation);

  sensor::Sensor *generation_sensor_{nullptr};
  std::vector<std::function<void()>> callbacks_;
  ESPPreferenceObject pref_;
  uint32_t record_crc_{0};
  uint32_t generation_{0};

  /// Each password lives in its own allocation that is never freed or rewritten, so the httpd task
  /// can keep reading one after it is replaced. A change costs 65 bytes at most; they are rare.
  std::atomic<const char *> password_{nullptr};
};

extern LocalPassword *global_local_password;  // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

}  // namespace esphome::local_password
