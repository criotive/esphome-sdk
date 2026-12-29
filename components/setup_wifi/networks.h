#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <vector>

namespace esphome::setup_wifi {

/// Python reserves these places in ESPHome's list, plus one for the current network.
static constexpr size_t MAX_SAVED_NETWORKS = 20;
static constexpr size_t MAX_TYPED_NETWORKS = 10;

/// Laid out as ESPHome's SavedWifiSettings, which is stored where the current network is.
struct Network {
  char ssid[33];
  char password[65];
};

inline bool same(const Network &a, const Network &b) {
  return strcmp(a.ssid, b.ssid) == 0 && strcmp(a.password, b.password) == 0;
}

inline bool contains(const std::vector<Network> &networks, const Network &network) {
  return std::any_of(networks.begin(), networks.end(),
                     [&network](const Network &other) { return same(other, network); });
}

/// False for a name or a password that Wi-Fi does not take. An open network has an empty password.
inline bool make_network(std::string_view ssid, std::string_view password, Network &network) {
  auto has_control = [](std::string_view text) {
    return std::any_of(text.begin(), text.end(), [](char c) { return static_cast<uint8_t>(c) < ' '; });
  };
  if (ssid.empty() || ssid.size() > 32 || has_control(ssid) || has_control(password) ||
      (!password.empty() && (password.size() < 8 || password.size() > 63)))
    return false;
  network = {};
  memcpy(network.ssid, ssid.data(), ssid.size());
  memcpy(network.password, password.data(), password.size());
  return true;
}

/// Adds one to the platform's list. False when that makes the list invalid, and then none of it counts.
inline bool add_saved(std::vector<Network> &networks, std::string_view ssid, std::string_view password) {
  Network network;
  if (networks.size() == MAX_SAVED_NETWORKS || !make_network(ssid, password, network) ||
      std::any_of(networks.begin(), networks.end(),
                  [&network](const Network &other) { return strcmp(other.ssid, network.ssid) == 0; }))
    return false;
  networks.push_back(network);
  return true;
}

/// The Wi-Fi networks typed at this device that worked, the last used first.
/// Stored as it is in memory: changing the layout makes every device forget them.
struct TypedNetworks {
  uint8_t count;
  Network networks[MAX_TYPED_NETWORKS];

  bool contains(const Network &network) const {
    return std::any_of(this->networks, this->networks + this->count,
                       [&network](const Network &other) { return same(other, network); });
  }

  /// Takes the place of one with the same name or, in a full list, of the last. False when nothing changed.
  bool put_first(const Network &network) {
    size_t place = 0;
    while (place < this->count && strcmp(this->networks[place].ssid, network.ssid) != 0)
      place++;
    if (place == 0 && this->count != 0 && strcmp(this->networks[0].password, network.password) == 0)
      return false;
    if (place == this->count) {
      if (this->count < MAX_TYPED_NETWORKS) {
        this->count++;
      } else {
        place--;
      }
    }
    for (; place > 0; place--)
      this->networks[place] = this->networks[place - 1];
    this->networks[0] = network;
    return true;
  }
};

/// The platform's list, as it is stored. Changing the layout makes every device wait for the next push.
struct StoredList {
  uint32_t record_crc;
  uint32_t version;
  uint32_t count;
  Network networks[MAX_SAVED_NETWORKS];

  /// A list counts only under the `ciotcfg` record it was pushed under: a device flashed for another
  /// organization forgets it.
  bool is_for(uint32_t crc) const {
    return this->record_crc == crc && this->version != 0 && this->count <= MAX_SAVED_NETWORKS;
  }
};

/// A network, and how early it is tried among those in range.
struct RankedNetwork {
  Network network;
  uint8_t rank;
};

/// Every network the device knows.
struct DeviceNetworks {
  /// The last that was typed, or through which the device reached the platform.
  Network current{};
  std::vector<Network> saved;
  TypedNetworks typed{};
  std::vector<Network> compiled;

  bool empty() const {
    return this->current.ssid[0] == '\0' && this->saved.empty() && this->typed.count == 0 && this->compiled.empty();
  }

  bool has(const Network &network) const {
    return same(network, this->current) || contains(this->saved, network) || this->typed.contains(network) ||
           contains(this->compiled, network);
  }

  /// The device joined it, by typing or, when `reached`, all the way to the platform. False when nothing changed.
  bool joined(const Network &network, bool was_typed, bool reached) {
    // One it does not have was typed too: its attempt ended after its time.
    const bool typed_here = was_typed || !this->has(network);
    if (!typed_here && !reached)
      return false;
    bool changed = (typed_here || this->typed.contains(network)) && this->typed.put_first(network);
    if (!same(network, this->current)) {
      this->current = network;
      changed = true;
    }
    return changed;
  }

  /// The current one, the platform's, the typed ones, the compiled ones. ESPHome uses only the first
  /// password of a name, so with each `turn` the next password of that name takes the first place.
  std::vector<RankedNetwork> in_order(size_t turn) const {
    std::vector<RankedNetwork> order;
    order.reserve(1 + this->saved.size() + this->typed.count + this->compiled.size());
    auto add = [&order](const Network &network, uint8_t rank) {
      if (network.ssid[0] != '\0' && std::none_of(order.begin(), order.end(), [&network](const RankedNetwork &other) {
            return same(other.network, network);
          }))
        order.push_back({network, rank});
    };
    add(this->current, 3);
    for (const Network &network : this->saved)
      add(network, 2);
    for (size_t i = 0; i < this->typed.count; i++)
      add(this->typed.networks[i], 1);
    for (const Network &network : this->compiled)
      add(network, 0);

    const std::vector<RankedNetwork> first_turn = order;
    for (size_t i = 0; i < order.size(); i++) {
      std::vector<size_t> places;
      size_t own = 0;
      for (size_t j = 0; j < order.size(); j++) {
        if (strcmp(first_turn[j].network.ssid, first_turn[i].network.ssid) != 0)
          continue;
        if (j == i)
          own = places.size();
        places.push_back(j);
      }
      order[i].network = first_turn[places[(own + turn) % places.size()]].network;
    }
    return order;
  }

  /// Whether a name has more than one password.
  bool takes_turns() const {
    const auto first = this->in_order(0), second = this->in_order(1);
    return !std::equal(first.begin(), first.end(), second.begin(),
                       [](const RankedNetwork &a, const RankedNetwork &b) { return same(a.network, b.network); });
  }
};

/// The time a network just typed has, alone, to connect.
class TypedTrial {
 public:
  static constexpr uint32_t TRIAL_MS = 30000;

  /// True when its time ended. Another network typed meanwhile starts again.
  bool is_over(const Network &network, uint32_t now) {
    if (!this->running_ || !same(network, this->network_)) {
      this->network_ = network;
      this->since_ = now;
      this->running_ = true;
    }
    return now - this->since_ >= TRIAL_MS;
  }
  void stop() { this->running_ = false; }
  bool running() const { return this->running_; }

 protected:
  Network network_{};
  uint32_t since_{0};
  bool running_{false};
};

}  // namespace esphome::setup_wifi
