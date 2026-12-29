#include "setup_wifi.h"

#include <esp_wifi.h>

#include <algorithm>
#include <cinttypes>
#include <cstring>
#include <limits>
#include <memory>
#include <string>

#include "network_list.h"

#include "esphome/components/local_password/local_password.h"
#include "esphome/core/application.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"

#ifdef USE_CIOTCFG
#include "esphome/components/ciotcfg/ciotcfg.h"
#endif
#ifdef USE_MQTT
#include "esphome/components/mqtt/mqtt_client.h"
#endif

namespace esphome::setup_wifi {

static const char *const TAG = "setup_wifi";

SetupWifi *global_setup_wifi = nullptr;  // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

/// ESPHome's own key (WiFiComponent::setup) for a device with no compiled network. Kept, so an older
/// firmware still finds the network after a rollback.
static constexpr uint32_t CURRENT_NETWORK_KEY = 88491487UL;
static constexpr uint32_t TYPED_NETWORKS_KEY = 0x54595057UL;
/// The portal saves a typed network before trying it: here, never over one that works.
static constexpr uint32_t UNTRIED_NETWORK_KEY = 0x54595055UL;
static constexpr uint32_t SAVED_NETWORKS_KEY = 0x53415657UL;
static constexpr uint32_t LAST_CHANGE_KEY = 0x43484157UL;
static constexpr size_t MAX_NETWORK_NAME = 31;
static constexpr size_t LOCK_LENGTH = 32;
/// The longest a WPA2 network accepts; a dashboard password may be one longer.
static constexpr size_t MAX_AP_PASSWORD = 63;
static constexpr uint32_t CHECK_INTERVAL_MS = 1000;
/// How long each password of a name is the one ESPHome uses for it.
static constexpr uint32_t PASSWORD_TURN_MS = 30000;
/// An upload whose sender vanished reports no end.
static constexpr uint32_t UPDATE_SILENCE_MS = 60000;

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

// The same record under the same key, in both directions.
static_assert(sizeof(Network) == sizeof(wifi::SavedWifiSettings));

static Network to_network(const wifi::WiFiAP &ap) {
  Network network{};
  strncpy(network.ssid, ap.get_ssid().c_str(), sizeof(network.ssid) - 1);
  strncpy(network.password, ap.get_password().c_str(), sizeof(network.password) - 1);
  return network;
}

static bool is_mqtt_connected() {
#ifdef USE_MQTT
  return mqtt::global_mqtt_client != nullptr && mqtt::global_mqtt_client->is_connected();
#else
  return true;
#endif
}

/// The credentials that made the connection, from the driver: ESPHome's list may hold others by now, and
/// a wrong password must never replace a right one. Empty when there is none.
static Network joined_network() {
  wifi_config_t config{};
  wifi_ap_record_t ap{};
  if (!wifi::global_wifi_component->is_connected() || esp_wifi_get_config(WIFI_IF_STA, &config) != ESP_OK ||
      esp_wifi_sta_get_ap_info(&ap) != ESP_OK)
    return {};
  // The driver leaves out the terminator of a name or password that fills its field.
  Network joined{};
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
  global_setup_wifi = this;
  this->name_network_();
  // Null in safe mode, where the network stays locked.
  if (local_password::global_local_password != nullptr) {
    this->open_();
    local_password::global_local_password->add_on_change_callback([this]() { this->open_(); });
  }
#ifdef USE_MQTT
  if (mqtt::global_mqtt_client != nullptr)
    mqtt::global_mqtt_client->set_on_connect([this](bool session_present) { this->mqtt_connections_++; });
#endif
#ifdef USE_OTA_STATE_LISTENER
  ota::get_global_ota_callback()->add_global_state_listener(this);
#endif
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
  for (const wifi::WiFiAP &ap : this->compiled_)
    this->networks_.compiled.push_back(to_network(ap));
  this->current_slot_ = global_preferences->make_preference<Network>(CURRENT_NETWORK_KEY, true);
  this->typed_slot_ = global_preferences->make_preference<TypedNetworks>(TYPED_NETWORKS_KEY, true);
  this->change_slot_ = global_preferences->make_preference<LastChange>(LAST_CHANGE_KEY, true);
  Network current{};
  this->current_slot_.load(&current);
  this->load_saved_();
  if (!this->typed_slot_.load(&this->networks_.typed) || this->networks_.typed.count > MAX_TYPED_NETWORKS) {
    // First boot with this list: the current network, when it is in no other, was typed into an older firmware.
    this->networks_.typed = {};
    if (current.ssid[0] != '\0' && !this->networks_.has(current))
      this->networks_.typed.put_first(current);
    this->typed_slot_.save(&this->networks_.typed);
  }
  this->networks_.current = current;
  this->use_known_networks_();
  this->untried_slot_ = global_preferences->make_preference<Network>(UNTRIED_NETWORK_KEY, true);
  Network untried{};
  // With nothing else to try, a typed network is tried until it works, also after a restart.
  if (this->loaded_count_ == 0 && this->untried_slot_.load(&untried) && untried.ssid[0] != '\0') {
    reserve_networks(wifi::global_wifi_component, 1);
    wifi::global_wifi_component->add_sta(this->to_ap_(untried));
  }

  LastChange last{};
  if (this->change_slot_.load(&last) && this->change_.restore(last)) {
    ESP_LOGW(TAG, "A restart interrupted Wi-Fi change %" PRIu32, last.operation);
    this->store_change_();
    global_preferences->sync();
  }
  if (this->change_sensor_ != nullptr)
    this->change_sensor_->publish_state(this->change_.report());
  if (this->bluetooth_sensor_ != nullptr) {
#ifdef USE_SETUP_BLUETOOTH
    this->bluetooth_sensor_->publish_state(1);
#else
    this->bluetooth_sensor_->publish_state(0);
#endif
  }
  this->set_interval("networks", CHECK_INTERVAL_MS, [this]() { this->check_networks_(); });
}

void SetupWifi::load_saved_() {
  this->saved_slot_ = global_preferences->make_preference<StoredList>(SAVED_NETWORKS_KEY, true);
#ifdef USE_CIOTCFG
  if (auto *cfg = ciotcfg::global_ciotcfg; cfg != nullptr && cfg->is_loaded()) {
    this->record_crc_ = cfg->record_crc();
    this->saved_version_ = cfg->wifi_networks_version();
    this->networks_.saved = cfg->take_wifi_networks();
  }
#endif
  auto stored = std::make_unique<StoredList>();
  if (this->saved_slot_.load(stored.get()) && stored->is_for(this->record_crc_)) {
    this->saved_version_ = stored->version;
    this->networks_.saved.assign(stored->networks, stored->networks + stored->count);
  }
  if (this->version_sensor_ != nullptr)
    this->version_sensor_->publish_state(this->saved_version_);
}

void SetupWifi::on_command(JsonObjectConst command, bool updating) {
  if (command["command"] == "wifi_networks") {
    this->take_list_(command);
  } else if (command["command"] == "wifi_switch") {
    this->change_network_(command, updating);
  }
}

void SetupWifi::take_list_(JsonObjectConst command) {
  const uint32_t version = command["version"] | 0U;
  std::vector<Network> networks;
  if (version == 0 || !read_networks(command["networks"], networks)) {
    ESP_LOGW(TAG, "Ignored a list of Wi-Fi networks that is not valid");
    return;
  }
  if (version != this->saved_version_) {
    // Before the list changes: it may no longer have the network in use, which stays as the current one.
    this->remember_connection_();
    this->networks_.saved = std::move(networks);
    this->saved_version_ = version;
    this->stale_ = true;

    auto stored = std::make_unique<StoredList>();
    stored->record_crc = this->record_crc_;
    stored->version = version;
    stored->count = this->networks_.saved.size();
    std::copy(this->networks_.saved.begin(), this->networks_.saved.end(), stored->networks);
    if (!this->saved_slot_.save(stored.get()) || !global_preferences->sync())
      ESP_LOGW(TAG, "Could not store the list of Wi-Fi networks; it is lost on reboot");
    ESP_LOGI(TAG, "Wi-Fi networks of the platform: %u, version %" PRIu32,
             static_cast<unsigned>(this->networks_.saved.size()), version);
  }
  if (this->version_sensor_ != nullptr)
    this->version_sensor_->publish_state(version);
}

void SetupWifi::change_network_(JsonObjectConst command, bool updating) {
  const uint32_t operation = command["operation"] | 0U;
  const JsonString ssid = command["ssid"].as<JsonString>();
  const JsonString password = command["password"].as<JsonString>();
  Network network{};
  bool possible = false;
  if (!ssid.isNull() && !password.isNull()) {
    possible = make_network({ssid.c_str(), ssid.size()}, {password.c_str(), password.size()}, network);
  } else if (!ssid.isNull() && this->saved_version_ != 0 && command["version"] == this->saved_version_) {
    for (const Network &saved : this->networks_.saved) {
      if (strcmp(saved.ssid, ssid.c_str()) == 0) {
        network = saved;
        possible = true;
      }
    }
  }

  const ChangeAnswer answer = this->change_.ask(operation, possible && !updating && !this->is_updating_(), millis());
  if (answer == ChangeAnswer::IGNORED) {
    ESP_LOGW(TAG, "Ignored a Wi-Fi change without a valid number");
    return;
  }
  if (answer != ChangeAnswer::STARTED) {
    if (answer == ChangeAnswer::REFUSED) {
      ESP_LOGW(TAG, "Refused Wi-Fi change %" PRIu32, operation);
      this->store_change_();
      global_preferences->sync();
    }
    if (this->change_.last().result != CHANGE_RUNNING && this->change_sensor_ != nullptr)
      this->change_sensor_->publish_state(this->change_.report());
    return;
  }

  ESP_LOGI(TAG, "Wi-Fi change %" PRIu32, operation);
  // The network to go back to, and the number, so that a restart from here on reports it.
  this->remember_connection_();
  this->store_change_();
  global_preferences->sync();
  this->target_ = network;
  this->target_typed_ = !password.isNull();
  this->trial_.stop();
  if (same(joined_network(), network)) {
    // The command itself came through it.
    this->end_change_(this->change_.end(CHANGE_WORKED));
    return;
  }
  this->connections_before_ = this->mqtt_connections_;
  const wifi::WiFiAP ap = this->to_ap_(network);
  wifi::global_wifi_component->set_sta(ap);
  this->loaded_count_ = 1;
  this->loaded_first_ = network;
  wifi::global_wifi_component->start_connecting(ap);
}

bool SetupWifi::follow_change_() {
  if (!this->change_.running())
    return false;
  if (!this->is_loaded_()) {
    this->end_change_(this->change_.end(CHANGE_NOT_CONNECTED));
    return false;
  }
  const bool joined = same(joined_network(), this->target_);
  const ChangeResult result =
      this->change_.step(joined, is_mqtt_connected(), this->mqtt_connections_ != this->connections_before_, millis());
  if (result != CHANGE_RUNNING) {
    this->end_change_(result);
    if (result != CHANGE_WORKED)
      this->return_to_known_networks_();
  }
  return true;
}

void SetupWifi::end_change_(ChangeResult result) {
  if (result == CHANGE_WORKED) {
    if (this->networks_.joined(this->target_, this->target_typed_, true))
      this->store_networks_();
    // ESPHome's list may have only this one.
    this->stale_ = true;
  }
  this->target_ = {};
  this->store_change_();
  if (!global_preferences->sync())
    ESP_LOGW(TAG, "Could not store the Wi-Fi change");
  ESP_LOGI(TAG, "Wi-Fi change ended with result %u", static_cast<unsigned>(result));
  if (this->change_sensor_ != nullptr)
    this->change_sensor_->publish_state(this->change_.report());
}

void SetupWifi::store_change_() {
  if (!this->change_slot_.save(&this->change_.last()))
    ESP_LOGW(TAG, "Could not store the Wi-Fi change");
}

void SetupWifi::try_network(const Network &network) {
  const wifi::WiFiAP ap = this->to_ap_(network);
  wifi::global_wifi_component->set_sta(ap);
  wifi::global_wifi_component->start_connecting(ap);
}

bool SetupWifi::is_joined(const Network &network) const { return same(joined_network(), network); }

void SetupWifi::restore_networks(const Network &tried) {
  // Without another to go back to it stays, as one typed in the portal does.
  if (this->networks_.empty() || wifi::global_wifi_component->is_connected())
    return;
  // A change sent by the platform meanwhile goes back by itself.
  if (this->change_.running())
    return;
  // Back already, there may still be an attempt under way to join it.
  if (!this->is_loaded_() && !same(this->typed_now_(), tried))
    return;
  this->trial_.stop();
  this->return_to_known_networks_();
}

#ifdef USE_OTA_STATE_LISTENER
void SetupWifi::on_ota_global_state(ota::OTAState state, float progress, uint8_t error, ota::OTAComponent *component) {
  this->update_seen_ = state != ota::OTA_ABORT && state != ota::OTA_ERROR;
  this->update_seen_at_ = millis();
}
#endif

bool SetupWifi::is_updating_() const {
  return this->update_seen_ && millis() - this->update_seen_at_ < UPDATE_SILENCE_MS;
}

void SetupWifi::check_networks_() {
  // ESPHome chooses its own after our setup(): one tied to the build, or the one of the current network.
  get(Slot{}) = this->untried_slot_;

  if (this->follow_change_())
    return;

  if (wifi::global_wifi_component->is_connected()) {
    this->trial_.stop();
    // At the next loss of connection the current password has the first turn again.
    this->stale_ |= this->turn_ != 0;
    this->turn_ = 0;
    this->remember_connection_();
    return;
  }

  const Network typed = this->typed_now_();
  if (typed.ssid[0] != '\0' && !same(typed, this->networks_.current)) {
    // With nothing to go back to, it is tried for as long as it takes.
    if (this->networks_.empty() || !this->trial_.is_over(typed, millis()))
      return;
  }
  if (!this->is_loaded_() || this->stale_) {
    this->use_known_networks_();
  } else if (this->takes_turns_ && millis() - this->loaded_at_ >= PASSWORD_TURN_MS) {
    this->next_passwords_();
  }
  if (this->trial_.running()) {
    this->trial_.stop();
    ESP_LOGW(TAG, "The typed Wi-Fi did not connect; back to the networks known before");
  }
}

void SetupWifi::remember_connection_() {
  const Network joined = joined_network();
  if (joined.ssid[0] == '\0' || !this->networks_.joined(joined, same(joined, this->typed_now_()), is_mqtt_connected()))
    return;
  this->stale_ = true;
  this->store_networks_();
  global_preferences->sync();
}

void SetupWifi::store_networks_() {
  if (!this->typed_slot_.save(&this->networks_.typed) || !this->current_slot_.save(&this->networks_.current))
    ESP_LOGW(TAG, "Could not store the Wi-Fi in use");
}

Network SetupWifi::typed_now_() const {
  const auto &networks = get(Networks{});
  return networks.size() == 1 && !this->is_loaded_() ? to_network(networks[0]) : Network{};
}

bool SetupWifi::is_loaded_() const {
  const auto &networks = get(Networks{});
  return networks.size() == this->loaded_count_ &&
         (networks.empty() || same(to_network(networks[0]), this->loaded_first_));
}

wifi::WiFiAP SetupWifi::to_ap_(const Network &network) const {
  // Compiled in, it may also have a fixed address, a hidden name or a certificate.
  for (const wifi::WiFiAP &compiled : this->compiled_) {
    if (same(to_network(compiled), network))
      return compiled;
  }
  wifi::WiFiAP ap;
  ap.set_ssid(network.ssid);
  ap.set_password(network.password);
  return ap;
}

std::vector<wifi::WiFiAP> SetupWifi::known_aps_() const {
  int highest = 0;
  for (const wifi::WiFiAP &ap : this->compiled_)
    highest = std::max<int>(highest, ap.get_priority());
  std::vector<wifi::WiFiAP> known;
  for (const RankedNetwork &item : this->networks_.in_order(this->turn_)) {
    known.push_back(this->to_ap_(item.network));
    // ESPHome joins the one with the highest priority in range, and lowers it at each failure. Few steps
    // apart, so a network that stopped working soon gives way to the others.
    if (item.rank != 0)
      known.back().set_priority(
          static_cast<int8_t>(std::min<int>(highest + item.rank, std::numeric_limits<int8_t>::max())));
  }
  return known;
}

void SetupWifi::use_known_networks_() {
  const auto known = this->known_aps_();
  auto *wifi = wifi::global_wifi_component;
  wifi->clear_sta();
  reserve_networks(wifi, known.size());
  for (const wifi::WiFiAP &ap : known)
    wifi->add_sta(ap);
  this->loaded_count_ = known.size();
  this->loaded_first_ = known.empty() ? Network{} : to_network(known[0]);
  this->loaded_at_ = millis();
  this->takes_turns_ = this->networks_.takes_turns();
  this->stale_ = false;
}

void SetupWifi::return_to_known_networks_() {
  this->use_known_networks_();
  // An attempt under way could still join the network that was just reported as failed.
  if (this->loaded_count_ != 0) {
    get(Selected{}) = 0;
    wifi::global_wifi_component->start_connecting(this->to_ap_(this->loaded_first_));
  }
}

void SetupWifi::next_passwords_() {
  this->turn_++;
  const auto known = this->known_aps_();
  // In place: every name keeps its position, so ESPHome's round over the list goes on.
  std::copy(known.begin(), known.end(), get(Networks{}).begin());
  this->loaded_first_ = to_network(known[0]);
  this->loaded_at_ = millis();
}

void SetupWifi::dump_config() {
  ESP_LOGCONFIG(TAG,
                "Setup Wi-Fi:\n"
                "  Network: %s\n"
                "  Password: %s\n"
                "  Known networks: %u, %u of them typed here\n"
                "  Networks of the platform: %u, version %" PRIu32,
                wifi::global_wifi_component->get_ap().get_ssid().c_str(),
                this->open_with_password_ ? "the device's local password" : "none (locked)",
                static_cast<unsigned>(this->loaded_count_), static_cast<unsigned>(this->networks_.typed.count),
                static_cast<unsigned>(this->networks_.saved.size()), this->saved_version_);
}

}  // namespace esphome::setup_wifi
