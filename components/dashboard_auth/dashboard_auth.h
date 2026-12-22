#pragma once

#include <atomic>
#include <cstdint>

#include "esphome/components/sensor/sensor.h"
#include "esphome/components/web_server/web_server.h"
#include "esphome/components/web_server_base/web_server_base.h"
#include "esphome/core/component.h"
#include "esphome/core/preferences.h"

namespace esphome::dashboard_auth {

static constexpr size_t MIN_PASSWORD_LENGTH = 8;
static constexpr size_t MAX_PASSWORD_LENGTH = 64;
static constexpr uint8_t MAX_FAILURES = 10;
static constexpr uint32_t LOCKOUT_MS = 60 * 1000;
static constexpr const char *USERNAME = "admin";

/// Printable ASCII without spaces, within the length bounds.
bool is_valid_password(const char *password, size_t length);

/// Gates the dashboard: portal first, then "no password yet", then the lockout, then digest auth.
class DashboardAuth : public Component, public AsyncWebHandler {
 public:
  void set_web_server(web_server::WebServer *web_server) { this->web_server_ = web_server; }
  void set_generation_sensor(sensor::Sensor *sensor) { this->generation_sensor_ = sensor; }

  void setup() override;
  void loop() override;
  void dump_config() override;
  /// Before web_server (WIFI - 1): handlers are tried in registration order.
  float get_setup_priority() const override { return setup_priority::WIFI - 0.5f; }

  bool canHandle(AsyncWebServerRequest *request) const override;
  void handleRequest(AsyncWebServerRequest *request) override;

  /// A pushed password; kept in NVS against the current record. False when it is not valid.
  bool apply_pushed(const std::string &password, int32_t generation);
  uint32_t generation() const { return this->generation_; }

 protected:
  struct Stored {
    uint32_t record_crc;
    uint32_t generation;
    char password[MAX_PASSWORD_LENGTH + 1];
  };

  void use_(const char *password, size_t length, uint32_t generation);
  bool locked_() const;
  bool portal_active_() const;
  /// POST /update: the portal's firmware upload, which checks the same credentials.
  static bool is_upload_(AsyncWebServerRequest *request);

  web_server::WebServer *web_server_{nullptr};
  sensor::Sensor *generation_sensor_{nullptr};
  ESPPreferenceObject pref_;
  uint32_t record_crc_{0};
  uint32_t generation_{0};

  /// Each password lives in its own allocation that is never freed or rewritten, so the httpd task
  /// can keep reading one after it is replaced. A change costs 65 bytes; they are rare.
  std::atomic<const char *> password_{nullptr};

  // failures_ and window_start_ are touched only on the httpd task.
  uint8_t failures_{0};
  uint32_t window_start_{0};
  /// millis() when the lockout began, 0 for none; cleared by loop() long before millis() wraps.
  std::atomic<uint32_t> locked_since_{0};
};

extern DashboardAuth *global_dashboard_auth;  // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

}  // namespace esphome::dashboard_auth
