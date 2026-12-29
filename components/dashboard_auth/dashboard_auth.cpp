#include "dashboard_auth.h"

#include <cinttypes>

#include "esphome/components/local_password/local_password.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

#ifdef USE_CAPTIVE_PORTAL
#include "esphome/components/captive_portal/captive_portal.h"
#endif

namespace esphome::dashboard_auth {

static const char *const TAG = "dashboard_auth";

static const char NO_PASSWORD_PAGE[] =
    "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><meta name=\"viewport\" "
    "content=\"width=device-width,initial-scale=1\"><title>Painel local</title></head>"
    "<body style=\"font-family:sans-serif;max-width:32em;margin:2em auto;padding:0 1em\">"
    "<h1>Painel local sem senha</h1><p>Esta controladora ainda n\xC3\xA3o recebeu a senha do painel. "
    "Ela recebe a senha ao se conectar \xC3\xA0 plataforma.</p>"
    "<p lang=\"en\">This controller has no dashboard password yet. It receives one when it connects to "
    "the platform.</p></body></html>";

void DashboardAuth::setup() {
  // Outside the auth middleware: it answers before credentials exist, and forwards to the portal.
  web_server_base::global_web_server_base->add_handler_without_auth(this);
  this->use_local_password_();
  local_password::global_local_password->add_on_change_callback([this]() { this->use_local_password_(); });
}

void DashboardAuth::use_local_password_() {
  const char *password = local_password::global_local_password->password();
  if (password == nullptr)
    return;
  auto *base = web_server_base::global_web_server_base;
  base->set_auth_username(USERNAME);
  base->set_auth_password(password);
  this->password_.store(password);
}

void DashboardAuth::dump_config() {
  ESP_LOGCONFIG(TAG,
                "Dashboard auth:\n"
                "  Password: %s",
                this->password_.load() != nullptr ? "set" : "none (closed)");
}

bool DashboardAuth::portal_active_() const {
#ifdef USE_CAPTIVE_PORTAL
  return captive_portal::global_captive_portal != nullptr && captive_portal::global_captive_portal->is_active();
#else
  return false;
#endif
}

void DashboardAuth::loop() {
  // Only the main loop retires a lockout; the httpd task may have started a newer one meanwhile.
  uint32_t since = this->locked_since_.load();
  if (since != 0 && millis() - since >= LOCKOUT_MS)
    this->locked_since_.compare_exchange_strong(since, 0);
}

bool DashboardAuth::locked_() const {
  const uint32_t since = this->locked_since_.load();
  return since != 0 && millis() - since < LOCKOUT_MS;
}

bool DashboardAuth::is_upload_(AsyncWebServerRequest *request) {
  if (request->method() != HTTP_POST)
    return false;
  char url[AsyncWebServerRequest::URL_BUF_SIZE];
  return request->url_to(url) == "/update";
}

bool DashboardAuth::canHandle(AsyncWebServerRequest *request) const {
  // The portal's upload takes the dashboard password once one is set, so it shares the lockout.
  // Without one it stays as open as the portal itself: Wi-Fi setup needs nothing more.
  if (is_upload_(request)) {
    if (this->password_.load() == nullptr)
      return false;
  } else if (!this->web_server_->canHandle(request)) {
    // Claims only what the dashboard would; everything else reaches its own handler.
    return false;
  } else if (this->portal_active_() || this->password_.load() == nullptr) {
    return true;
  }
  if (this->locked_())
    return true;
  // No credentials sent: the auth middleware asks for them, and nothing is counted.
  if (!request->hasHeader("Authorization"))
    return false;
  return !request->authenticate(USERNAME, this->password_.load());
}

void DashboardAuth::handleRequest(AsyncWebServerRequest *request) {
  if (this->portal_active_() && !is_upload_(request)) {
#ifdef USE_CAPTIVE_PORTAL
    auto *portal = captive_portal::global_captive_portal;
    if (portal->canHandle(request)) {
      portal->handleRequest(request);
      return;
    }
#endif
    request->send(404);
    return;
  }
  if (this->password_.load() == nullptr) {
    request->send(503, "text/html; charset=utf-8", NO_PASSWORD_PAGE);
    return;
  }
  if (this->locked_()) {
    // send() maps any status it does not know, 429 included, to 500.
    httpd_req_t *req = *request;
    httpd_resp_set_status(req, "429 Too Many Requests");
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_set_hdr(req, "Retry-After", "60");
    httpd_resp_sendstr(req, "Too many wrong passwords. Try again in a minute.");
    return;
  }

  // Claimed only for a wrong password.
  const uint32_t now = millis();
  if (this->failures_ == 0 || now - this->window_start_ > LOCKOUT_MS) {
    this->failures_ = 0;
    this->window_start_ = now;
  }
  if (++this->failures_ >= MAX_FAILURES) {
    this->failures_ = 0;
    this->locked_since_.store(now | 1u);
    ESP_LOGW(TAG, "%u wrong passwords: locked for %" PRIu32 " s", MAX_FAILURES, LOCKOUT_MS / 1000);
  }
  request->requestAuthentication();
}

}  // namespace esphome::dashboard_auth
