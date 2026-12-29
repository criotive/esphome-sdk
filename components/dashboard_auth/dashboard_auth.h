#pragma once

#include <atomic>
#include <cstdint>

#include "esphome/components/web_server/web_server.h"
#include "esphome/components/web_server_base/web_server_base.h"
#include "esphome/core/component.h"

namespace esphome::dashboard_auth {

static constexpr uint8_t MAX_FAILURES = 10;
static constexpr uint32_t LOCKOUT_MS = 60 * 1000;
static constexpr const char *USERNAME = "admin";

/// Gates the dashboard: portal first, then "no password yet", then the lockout, then digest auth.
class DashboardAuth : public Component, public AsyncWebHandler {
 public:
  void set_web_server(web_server::WebServer *web_server) { this->web_server_ = web_server; }

  void setup() override;
  void loop() override;
  void dump_config() override;
  /// Before web_server (WIFI - 1): handlers are tried in registration order.
  float get_setup_priority() const override { return setup_priority::WIFI - 0.5f; }

  bool canHandle(AsyncWebServerRequest *request) const override;
  void handleRequest(AsyncWebServerRequest *request) override;

 protected:
  void use_local_password_();
  bool locked_() const;
  bool portal_active_() const;
  /// POST /update: the portal's firmware upload, which checks the same credentials.
  static bool is_upload_(AsyncWebServerRequest *request);

  web_server::WebServer *web_server_{nullptr};
  /// The one ESPHome's digest auth has, read from the httpd task too.
  std::atomic<const char *> password_{nullptr};

  // failures_ and window_start_ are touched only on the httpd task.
  uint8_t failures_{0};
  uint32_t window_start_{0};
  /// millis() when the lockout began, 0 for none; cleared by loop() long before millis() wraps.
  std::atomic<uint32_t> locked_since_{0};
};

}  // namespace esphome::dashboard_auth
