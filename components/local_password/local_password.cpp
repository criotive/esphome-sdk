#include "local_password.h"

#include <cinttypes>
#include <cstring>

#include "esphome/core/helpers.h"
#include "esphome/core/log.h"

#ifdef USE_CIOTCFG
#include "esphome/components/ciotcfg/ciotcfg.h"
#endif

namespace esphome::local_password {

static const char *const TAG = "local_password";

LocalPassword *global_local_password = nullptr;  // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

bool is_valid_password(const char *password, size_t length) {
  if (password == nullptr || length < MIN_PASSWORD_LENGTH || length > MAX_PASSWORD_LENGTH)
    return false;
  for (size_t i = 0; i < length; i++) {
    if (password[i] <= ' ' || password[i] > '~')
      return false;
  }
  return true;
}

void LocalPassword::setup() {
  global_local_password = this;
  // The key it had inside dashboard_auth: devices updated from v0.8.0 keep a password pushed to them.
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
    stored.password[sizeof(stored.password) - 1] = '\0';
    const size_t length = strlen(stored.password);
    if (is_valid_password(stored.password, length)) {
      this->use_(stored.password, length, stored.generation);
      ESP_LOGI(TAG, "Using pushed password, generation %" PRIu32, stored.generation);
      return;
    }
  }
  if (record_password != nullptr && is_valid_password(record_password, strlen(record_password))) {
    this->use_(record_password, strlen(record_password), record_generation);
    ESP_LOGI(TAG, "Using the record's password, generation %" PRIu32, record_generation);
    return;
  }
  ESP_LOGW(TAG, "No local password yet: the dashboard and the setup Wi-Fi stay closed");
  if (this->generation_sensor_ != nullptr)
    this->generation_sensor_->publish_state(0);
}

void LocalPassword::dump_config() {
  ESP_LOGCONFIG(TAG,
                "Local password:\n"
                "  Password: %s\n"
                "  Generation: %" PRIu32,
                this->password_.load() != nullptr ? "set" : "none", this->generation_);
}

void LocalPassword::use_(const char *password, size_t length, uint32_t generation) {
  // Never freed: see password_.
  char *buffer = new char[length + 1];  // NOLINT(cppcoreguidelines-owning-memory)
  memcpy(buffer, password, length);
  buffer[length] = '\0';
  this->password_.store(buffer);
  this->generation_ = generation;
  if (this->generation_sensor_ != nullptr)
    this->generation_sensor_->publish_state(generation);
}

bool LocalPassword::apply_pushed(const std::string &password, int32_t generation) {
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
  for (auto &callback : this->callbacks_)
    callback();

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

}  // namespace esphome::local_password
