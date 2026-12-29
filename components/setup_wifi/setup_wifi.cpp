#include "setup_wifi.h"

#include <esp_wifi.h>

#include <algorithm>
#include <cstring>
#include <limits>
#include <string>

#include "esphome/components/local_password/local_password.h"
#include "esphome/core/application.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"

namespace esphome::setup_wifi {

static const char *const TAG = "setup_wifi";

/// ESPHome's own key (WiFiComponent::setup) for a device with no compiled network. Kept, so an older
/// firmware still finds the network after a rollback.
static constexpr uint32_t CURRENT_NETWORK_KEY = 88491487UL;
static constexpr uint32_t TYPED_NETWORKS_KEY = 0x54595057UL;
/// The portal saves a typed network before trying it: here, never over one that works.
static constexpr uint32_t UNTRIED_NETWORK_KEY = 0x54595055UL;
static constexpr size_t MAX_NETWORK_NAME = 31;
static constexpr size_t LOCK_LENGTH = 32;
/// The longest a WPA2 network accepts; a dashboard password may be one longer.
static constexpr size_t MAX_AP_PASSWORD = 63;
static constexpr uint32_t CHECK_INTERVAL_MS = 1000;
static constexpr uint32_t TRIAL_MS = 30000;

// ESPHome has no public way to read its list of networks, or to choose where it saves a typed one. An
// explicit instantiation may name a protected member; a rename there fails our build.
template<typename Name, auto MEMBER> struct WifiMember {
  friend auto &get(Name) { return wifi::global_wifi_component->*MEMBER; }
};
struct Networks {
  friend auto &get(Networks);
};
struct Selected {
  friend auto &get(Selected);
};
struct Slot {
  friend auto &get(Slot);
};
template struct WifiMember<Networks, &wifi::WiFiComponent::sta_>;
template struct WifiMember<Selected, &wifi::WiFiComponent::selected_sta_index_>;
template struct WifiMember<Slot, &wifi::WiFiComponent::pref_>;

/// Before 2026.12 the list is sized at run time; from there on, by the slots __init__.py requests.
template<typename Wifi> static void reserve_networks(Wifi *wifi, size_t count) {
  if constexpr (requires { wifi->init_sta(count); })
    wifi->init_sta(count);
}

static wifi::SavedWifiSettings to_saved(const char *ssid, const char *password) {
  wifi::SavedWifiSettings saved{};
  strncpy(saved.ssid, ssid, sizeof(saved.ssid) - 1);
  strncpy(saved.password, password, sizeof(saved.password) - 1);
  return saved;
}

static wifi::SavedWifiSettings to_saved(const wifi::WiFiAP &ap) {
  return to_saved(ap.get_ssid().c_str(), ap.get_password().c_str());
}

static wifi::WiFiAP to_ap(const wifi::SavedWifiSettings &network) {
  wifi::WiFiAP ap;
  ap.set_ssid(network.ssid);
  ap.set_password(network.password);
  return ap;
}

static bool same(const wifi::SavedWifiSettings &a, const wifi::SavedWifiSettings &b) {
  return strcmp(a.ssid, b.ssid) == 0 && strcmp(a.password, b.password) == 0;
}

/// The credentials that made the connection, from the driver: ESPHome's list may hold others by now, and
/// a wrong password must never replace a right one. Empty when there is none.
static wifi::SavedWifiSettings joined_network() {
  wifi_config_t config{};
  wifi_ap_record_t ap{};
  if (esp_wifi_get_config(WIFI_IF_STA, &config) != ESP_OK || esp_wifi_sta_get_ap_info(&ap) != ESP_OK)
    return {};
  // The driver leaves out the terminator of a name or password that fills its field.
  wifi::SavedWifiSettings joined{};
  memcpy(joined.ssid, config.sta.ssid, sizeof(config.sta.ssid));
  memcpy(joined.password, config.sta.password, sizeof(config.sta.password));
  if (strcmp(joined.ssid, reinterpret_cast<const char *>(ap.ssid)) != 0)
    return {};
  return joined;
}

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
  this->load_networks_();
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

void SetupWifi::load_networks_() {
  const auto &compiled = get(Networks{});
  this->compiled_.assign(compiled.begin(), compiled.end());
  this->current_slot_ = global_preferences->make_preference<wifi::SavedWifiSettings>(CURRENT_NETWORK_KEY, true);
  this->typed_slot_ = global_preferences->make_preference<decltype(this->typed_)>(TYPED_NETWORKS_KEY, true);
  if (!this->current_slot_.load(&this->current_))
    this->current_ = {};
  if (!this->typed_slot_.load(&this->typed_) || this->typed_.count > MAX_TYPED_NETWORKS)
    this->typed_ = {};
  this->use_known_networks_();
  this->untried_slot_ = global_preferences->make_preference<wifi::SavedWifiSettings>(UNTRIED_NETWORK_KEY, true);
  wifi::SavedWifiSettings untried{};
  // With nothing else to try, a typed network is tried until it works, also after a restart.
  if (this->known_count_ == 0 && this->untried_slot_.load(&untried) && untried.ssid[0] != '\0') {
    reserve_networks(wifi::global_wifi_component, 1);
    wifi::global_wifi_component->add_sta(to_ap(untried));
  }
  this->set_interval("networks", CHECK_INTERVAL_MS, [this]() { this->check_networks_(); });
}

void SetupWifi::check_networks_() {
  // ESPHome chooses its own after our setup(): one tied to the build, or the one of the current network.
  get(Slot{}) = this->untried_slot_;

  if (wifi::global_wifi_component->is_connected()) {
    const wifi::SavedWifiSettings joined = joined_network();
    if (joined.ssid[0] == '\0')
      return;
    this->trying_ = false;
    if (!this->remember_(joined) && this->in_use_())
      return;
    this->use_known_networks_();
    if (!this->current_slot_.save(&this->current_) || !global_preferences->sync())
      ESP_LOGW(TAG, "Could not save the Wi-Fi in use");
    get(Selected{}) = 0;
    return;
  }

  const auto &networks = get(Networks{});
  if (this->in_use_())
    return;
  // ESPHome leaves a network that was just typed alone in its list.
  if (networks.size() == 1) {
    const wifi::SavedWifiSettings typed = to_saved(networks[0]);
    if (this->known_count_ == 0)
      return;
    if (!same(typed, this->current_)) {
      if (!this->trying_ || !same(typed, this->trial_)) {
        this->trial_ = typed;
        this->trial_started_ = millis();
        this->trying_ = true;
        return;
      }
      if (millis() - this->trial_started_ < TRIAL_MS)
        return;
    }
  }
  this->use_known_networks_();
  if (this->trying_) {
    this->trying_ = false;
    ESP_LOGW(TAG, "The typed Wi-Fi did not connect; back to the networks known before");
  }
}

bool SetupWifi::remember_(const wifi::SavedWifiSettings &joined) {
  const bool listed = !this->is_compiled_(joined) && this->typed_.put_first(joined);
  if (listed && !this->typed_slot_.save(&this->typed_))
    ESP_LOGW(TAG, "Could not keep the typed Wi-Fi");
  if (same(joined, this->current_))
    return listed;
  this->current_ = joined;
  return true;
}

bool SetupWifi::is_compiled_(const wifi::SavedWifiSettings &network) const {
  return std::any_of(this->compiled_.begin(), this->compiled_.end(),
                     [&network](const wifi::WiFiAP &ap) { return same(to_saved(ap), network); });
}

bool SetupWifi::in_use_() const {
  const auto &networks = get(Networks{});
  return networks.size() == this->known_count_ &&
         (networks.empty() || same(to_saved(networks[0]), this->first_known_));
}

void SetupWifi::use_known_networks_() {
  int highest = 0;
  for (const wifi::WiFiAP &ap : this->compiled_)
    highest = std::max<int>(highest, ap.get_priority());

  std::vector<wifi::WiFiAP> known;
  known.reserve(1 + this->typed_.count + this->compiled_.size());
  auto is_known = [&known](const wifi::SavedWifiSettings &network) {
    return std::any_of(known.begin(), known.end(),
                       [&network](const wifi::WiFiAP &ap) { return same(to_saved(ap), network); });
  };
  // ESPHome joins the one with the highest priority in range, and lowers it at each failure. One step
  // apart, so a network that stopped working soon gives way to the next.
  auto add = [&](const wifi::SavedWifiSettings &network, int priority) {
    if (network.ssid[0] == '\0' || is_known(network))
      return;
    wifi::WiFiAP ap = to_ap(network);
    for (const wifi::WiFiAP &compiled : this->compiled_) {
      // Compiled in, it may also have a fixed address, a hidden name or a certificate.
      if (same(to_saved(compiled), network))
        ap = compiled;
    }
    ap.set_priority(static_cast<int8_t>(std::min<int>(priority, std::numeric_limits<int8_t>::max())));
    known.push_back(ap);
  };
  add(this->current_, highest + 2);
  for (size_t i = 0; i < this->typed_.count; i++)
    add(this->typed_.networks[i], highest + 1);
  for (const wifi::WiFiAP &ap : this->compiled_) {
    if (!is_known(to_saved(ap)))
      known.push_back(ap);
  }

  auto *wifi = wifi::global_wifi_component;
  wifi->clear_sta();
  reserve_networks(wifi, known.size());
  for (const wifi::WiFiAP &ap : known)
    wifi->add_sta(ap);
  this->known_count_ = known.size();
  this->first_known_ = known.empty() ? wifi::SavedWifiSettings{} : to_saved(known[0]);
}

void SetupWifi::dump_config() {
  ESP_LOGCONFIG(TAG,
                "Setup Wi-Fi:\n"
                "  Network: %s\n"
                "  Password: %s\n"
                "  Known networks: %u, %u of them typed here",
                wifi::global_wifi_component->get_ap().get_ssid().c_str(),
                this->open_with_password_ ? "the device's local password" : "none (locked)",
                static_cast<unsigned>(this->known_count_), static_cast<unsigned>(this->typed_.count));
}

}  // namespace esphome::setup_wifi
