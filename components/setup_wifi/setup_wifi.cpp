#include "setup_wifi.h"

#include <cstring>
#include <string>

#include "esphome/components/local_password/local_password.h"
#include "esphome/core/application.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"

namespace esphome::setup_wifi {

static const char *const TAG = "setup_wifi";

/// ESPHome's own key (WiFiComponent::setup) for a device with no compiled network.
static constexpr uint32_t TYPED_NETWORK_KEY = 88491487UL;
static constexpr size_t MAX_NETWORK_NAME = 31;
static constexpr size_t LOCK_LENGTH = 32;
/// The longest a WPA2 network accepts; a dashboard password may be one longer.
static constexpr size_t MAX_AP_PASSWORD = 63;
static constexpr uint32_t KEEP_INTERVAL_MS = 5000;

static void set_ap_password(const char *password) {
  // get_ap() first: set_ap() replaces the whole access point, name and channel included.
  wifi::WiFiAP ap = wifi::global_wifi_component->get_ap();
  ap.set_password(password);
  wifi::global_wifi_component->set_ap(ap);
}

void SetupWifi::lock() {
  uint8_t bytes[LOCK_LENGTH];
  char password[LOCK_LENGTH + 1];
  random_bytes(bytes, sizeof(bytes));
  for (size_t i = 0; i < LOCK_LENGTH; i++)
    password[i] = 'a' + bytes[i] % 26;
  password[LOCK_LENGTH] = '\0';
  set_ap_password(password);
}

void SetupWifi::setup() {
  this->name_network_();
  // Null in safe mode, where the network stays locked.
  if (local_password::global_local_password != nullptr) {
    this->open_();
    local_password::global_local_password->add_on_change_callback([this]() { this->open_(); });
  }
  this->use_typed_network_();
}

void SetupWifi::open_() {
  const char *password = local_password::global_local_password->password();
  if (password == nullptr || strlen(password) > MAX_AP_PASSWORD) {
    this->lock();
    this->open_with_password_ = false;
    return;
  }
  set_ap_password(password);
  this->open_with_password_ = true;
}

void SetupWifi::name_network_() {
  const std::string name(App.get_name().c_str());
  std::string network = "criotive - " + name;
  if (network.length() > MAX_NETWORK_NAME) {
    // Its end is what tells two devices apart.
    network = name.length() > MAX_NETWORK_NAME ? name.substr(name.length() - MAX_NETWORK_NAME) : name;
  }
  wifi::WiFiAP ap = wifi::global_wifi_component->get_ap();
  ap.set_ssid(network);
  wifi::global_wifi_component->set_ap(ap);
  if (this->network_sensor_ != nullptr)
    this->network_sensor_->publish_state(network);
}

void SetupWifi::use_typed_network_() {
  auto *wifi = wifi::global_wifi_component;
  if (!wifi->has_sta())
    return;

  this->typed_ = global_preferences->make_preference<wifi::SavedWifiSettings>(TYPED_NETWORK_KEY, true);
  wifi::SavedWifiSettings typed{};
  if (this->typed_.load(&typed) && typed.ssid[0] != '\0') {
    // With no compiled network left, ESPHome loads the typed one, and saves the next under the same key.
    wifi->clear_sta();
    return;
  }

  this->typed_in_this_build_ =
      global_preferences->make_preference<wifi::SavedWifiSettings>(App.get_config_version_hash(), true);
  // Not on the connection event: Improv saves the network it was given only after connecting to it.
  this->set_interval("keep", KEEP_INTERVAL_MS, [this]() { this->keep_typed_network_(); });
}

void SetupWifi::keep_typed_network_() {
  if (!wifi::global_wifi_component->is_connected())
    return;
  wifi::SavedWifiSettings typed{};
  if (!this->typed_in_this_build_.load(&typed) || typed.ssid[0] == '\0')
    return;
  // Both must match the connection: a typed network that does not work must not replace the compiled ones.
  const wifi::WiFiAP connected = wifi::global_wifi_component->get_sta();
  if (strcmp(connected.get_ssid().c_str(), typed.ssid) != 0 ||
      strcmp(connected.get_password().c_str(), typed.password) != 0)
    return;

  wifi::SavedWifiSettings kept{};
  if (this->typed_.load(&kept) && memcmp(&kept, &typed, sizeof(typed)) == 0)
    return;
  if (!this->typed_.save(&typed) || !global_preferences->sync())
    ESP_LOGW(TAG, "Could not keep the typed Wi-Fi; the next update loses it");
}

void SetupWifi::dump_config() {
  ESP_LOGCONFIG(TAG,
                "Setup Wi-Fi:\n"
                "  Network: %s\n"
                "  Password: %s",
                wifi::global_wifi_component->get_ap().get_ssid().c_str(),
                this->open_with_password_ ? "the device's local password" : "none (locked)");
}

}  // namespace esphome::setup_wifi
