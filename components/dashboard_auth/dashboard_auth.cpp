#include "dashboard_auth.h"

#include <cinttypes>
#include <cstring>

#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"

#ifdef USE_CAPTIVE_PORTAL
#include "esphome/components/captive_portal/captive_portal.h"
#endif
#ifdef USE_CIOTCFG
#include "esphome/components/ciotcfg/ciotcfg.h"
#endif

namespace esphome::dashboard_auth {

static const char *const TAG = "dashboard_auth";

DashboardAuth *global_dashboard_auth = nullptr;  // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static const char NO_PASSWORD_PAGE[] =
    "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><meta name=\"viewport\" "
    "content=\"width=device-width,initial-scale=1\"><title>Painel local</title></head>"
    "<body style=\"font-family:sans-serif;max-width:32em;margin:2em auto;padding:0 1em\">"
    "<h1>Painel local sem senha</h1><p>Esta controladora ainda n\xC3\xA3o recebeu a senha do painel. "
    "Ela recebe a senha ao se conectar \xC3\xA0 plataforma.</p>"
    "<p lang=\"en\">This controller has no dashboard password yet. It receives one when it connects to "
    "the platform.</p></body></html>";

bool is_valid_password(const char *password, size_t length) {
  if (password == nullptr || length < MIN_PASSWORD_LENGTH || length > MAX_PASSWORD_LENGTH)
    return false;
  for (size_t i = 0; i < length; i++) {
    if (password[i] <= ' ' || password[i] > '~')
      return false;
  }
  return true;
}

void DashboardAuth::setup() {
  global_dashboard_auth = this;
  // Outside the auth middleware: it answers before credentials exist, and forwards to the portal.
  web_server_base::global_web_server_base->add_handler_without_auth(this);
  this->pref_ = global_preferences->make_preference<Stored>(fnv1_hash("dashboard_auth"), true);

  const char *record_password = nullptr;
  uint32_t record_generation = 0;
#ifdef USE_CIOTCFG
  if (auto *cfg = ciotcfg::global_ciotcfg; cfg != nullptr && cfg->is_loaded()) {
    this->record_crc_ = cfg->record_crc();
    if (cfg->dashboard_password_generation() > 0) {
      record_password = cfg->dashboard_password().c_str();
      record_generation = cfg->dashboard_password_generation();
    }
  }
#endif

  // A pushed password counts only under the record it was pushed under: a re-flash for another
  // organization writes a new record, and the old organization's password must not survive it.
  Stored stored{};
  if (this->pref_.load(&stored) && stored.record_crc == this->record_crc_ && stored.generation > 0) {
    stored.password[MAX_PASSWORD_LENGTH] = '\0';
    const size_t length = strlen(stored.password);
    if (is_valid_password(stored.password, length)) {
      this->use_(stored.password, length, stored.generation);
      ESP_LOGI(TAG, "Using pushed password, generation %" PRIu32, stored.generation);
      return;
    }
  }
  if (record_password != nullptr) {
    this->use_(record_password, strlen(record_password), record_generation);
    ESP_LOGI(TAG, "Using the record's password, generation %" PRIu32, record_generation);
    return;
  }
  ESP_LOGW(TAG, "No dashboard password yet: the dashboard stays closed");
  if (this->generation_sensor_ != nullptr)
    this->generation_sensor_->publish_state(0);
}

void DashboardAuth::dump_config() {
  ESP_LOGCONFIG(TAG,
                "Dashboard auth:\n"
                "  Password: %s\n"
                "  Generation: %" PRIu32,
                this->password_.load() != nullptr ? "set" : "none (closed)", this->generation_);
}

void DashboardAuth::use_(const char *password, size_t length, uint32_t generation) {
  // Never freed: see password_.
  char *buffer = new char[length + 1];  // NOLINT(cppcoreguidelines-owning-memory)
  memcpy(buffer, password, length);
  buffer[length] = '\0';
  auto *base = web_server_base::global_web_server_base;
  base->set_auth_username(USERNAME);
  base->set_auth_password(buffer);
  this->password_.store(buffer);
  this->generation_ = generation;
  if (this->generation_sensor_ != nullptr)
    this->generation_sensor_->publish_state(generation);
}

bool DashboardAuth::apply_pushed(const std::string &password, int32_t generation) {
  if (generation < 1 || !is_valid_password(password.c_str(), password.size())) {
    ESP_LOGW(TAG, "Ignored a pushed password: invalid password or generation");
    return false;
  }
  const char *current = this->password_.load();
  if (static_cast<uint32_t>(generation) == this->generation_ && current != nullptr && password == current) {
    if (this->generation_sensor_ != nullptr)
      this->generation_sensor_->publish_state(this->generation_);
    return true;
  }
  this->use_(password.c_str(), password.size(), generation);

  Stored stored{};
  stored.record_crc = this->record_crc_;
  stored.generation = generation;
  memcpy(stored.password, password.c_str(), password.size());
  // Synced now: the default flash write interval would lose it to a reboot within a minute.
  if (!this->pref_.save(&stored) || !global_preferences->sync())
    ESP_LOGW(TAG, "Could not persist the pushed password; it is lost on reboot");
  ESP_LOGI(TAG, "Applied pushed password, generation %" PRId32, generation);
  return true;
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
