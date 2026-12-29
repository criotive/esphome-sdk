#pragma once

#include <vector>

#include "networks.h"

#include "esphome/components/json/json_util.h"

namespace esphome::setup_wifi {

/// The platform's list, from the `wifi_networks` command or the `ciotcfg` record: [{"ssid": …, "password": …}].
/// False when any of it is not valid: the list is taken whole or not at all.
inline bool read_networks(JsonVariantConst list, std::vector<Network> &networks) {
  networks.clear();
  if (!list.is<JsonArrayConst>())
    return false;
  for (JsonVariantConst item : list.as<JsonArrayConst>()) {
    const JsonString ssid = item["ssid"].as<JsonString>();
    const JsonString password = item["password"].as<JsonString>();
    if (ssid.isNull() || (password.isNull() && !item["password"].isNull()) ||
        !add_saved(networks, {ssid.c_str(), ssid.size()}, {password.isNull() ? "" : password.c_str(), password.size()}))
      return false;
  }
  return true;
}

}  // namespace esphome::setup_wifi
