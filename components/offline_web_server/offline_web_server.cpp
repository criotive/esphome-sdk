#include "offline_web_server.h"

#include "esphome/components/mqtt/mqtt_client.h"
#include "esphome/core/log.h"

#ifdef USE_CAPTIVE_PORTAL
#include "esphome/components/captive_portal/captive_portal.h"
#endif

namespace esphome::offline_web_server {

static const char *const TAG = "offline_web_server";

void OfflineWebServer::setup() {
  // Outside the auth middleware: the captive portal it forwards to takes no credentials.
  web_server_base::global_web_server_base->add_handler_without_auth(this);
}

void OfflineWebServer::loop() {
  const bool want = !mqtt::global_mqtt_client->is_connected();
  this->mqtt_up_.store(!want, std::memory_order_relaxed);
  if (want == this->listening_)
    return;
  // Refcounted: the captive portal holds its own reference, so this never stops the portal.
  if (want) {
    web_server_base::global_web_server_base->init();
    ESP_LOGI(TAG, "MQTT down: web server on");
  } else {
    web_server_base::global_web_server_base->deinit();
    ESP_LOGI(TAG, "MQTT up: web server off");
  }
  this->listening_ = want;
}

void OfflineWebServer::dump_config() { ESP_LOGCONFIG(TAG, "Offline web server: dashboard only while MQTT is down"); }

bool OfflineWebServer::canHandle(AsyncWebServerRequest *request) const {
  // Claims only what the dashboard would; the portal's own paths and /update pass through.
  bool blocked = this->mqtt_up_.load(std::memory_order_relaxed);
#ifdef USE_CAPTIVE_PORTAL
  blocked = blocked || (captive_portal::global_captive_portal != nullptr &&
                        captive_portal::global_captive_portal->is_active());
#endif
  return blocked && this->web_server_->canHandle(request);
}

void OfflineWebServer::handleRequest(AsyncWebServerRequest *request) {
#ifdef USE_CAPTIVE_PORTAL
  auto *portal = captive_portal::global_captive_portal;
  if (portal != nullptr && portal->canHandle(request)) {
    portal->handleRequest(request);
    return;
  }
#endif
  request->send(404);
}

}  // namespace esphome::offline_web_server
