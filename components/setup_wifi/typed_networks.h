#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace esphome::setup_wifi {

/// The Wi-Fi networks typed at this device that worked, the last used first.
/// Stored as it is in memory: changing the layout makes every device forget them.
template<typename Network, size_t CAPACITY> struct TypedNetworks {
  uint8_t count;
  Network networks[CAPACITY];

  /// Takes the place of one with the same name or, in a full list, of the last. False when nothing changed.
  bool put_first(const Network &network) {
    size_t place = 0;
    while (place < this->count && strcmp(this->networks[place].ssid, network.ssid) != 0)
      place++;
    if (place == 0 && this->count != 0 && strcmp(this->networks[0].password, network.password) == 0)
      return false;
    if (place == this->count) {
      if (this->count < CAPACITY) {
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

}  // namespace esphome::setup_wifi
