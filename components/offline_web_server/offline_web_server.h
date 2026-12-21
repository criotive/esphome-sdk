#pragma once

#include <atomic>

#include "esphome/core/component.h"
#include "esphome/components/web_server/web_server.h"
#include "esphome/components/web_server_base/web_server_base.h"

namespace esphome::offline_web_server {

/// Stops the web_server listener while MQTT is connected, and hands the dashboard's requests to the
/// captive portal while the fallback access point is up.
class OfflineWebServer : public Component, public AsyncWebHandler {
 public:
  void set_web_server(web_server::WebServer *web_server) { this->web_server_ = web_server; }

  void setup() override;
  void loop() override;
  void dump_config() override;
  /// Must set up before web_server (WIFI - 1): handlers are tried in registration order, and this
  /// one has to be asked before the dashboard's.
  float get_setup_priority() const override { return setup_priority::WIFI - 0.5f; }

  bool canHandle(AsyncWebServerRequest *request) const override;
  void handleRequest(AsyncWebServerRequest *request) override;

 protected:
  web_server::WebServer *web_server_{nullptr};
  /// Whether web_server's own init() reference is held; it takes one in setup().
  bool listening_{true};
  /// Read on the httpd task: another listener owner (e.g. prometheus) can keep port 80 open.
  std::atomic<bool> mqtt_up_{false};
};

}  // namespace esphome::offline_web_server
