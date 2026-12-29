#pragma once

#include "esphome/core/defines.h"

#ifdef USE_ESP32

#include "esphome/components/json/json_util.h"
#include "esphome/core/component.h"

#ifdef USE_SETUP_WIFI
#include "esphome/components/setup_wifi/network_list.h"
#endif

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace esphome::ciotcfg {

/// Wire format of the record, mirrored by DeviceConfigBlob.cs on the platform side. The two
/// are one format described in two languages: a change to either needs a FORMAT_VERSION bump in
/// both, and a device rejects a record whose version is 0 or newer than this.
///
/// 0x00  4  magic "CIOT"
/// 0x04  2  format version
/// 0x06  2  reserved (0)
/// 0x08  4  payload length
/// 0x0C  4  CRC-32 (ISO-HDLC) of the payload
/// 0x10  n  UTF-8 JSON payload
static constexpr size_t HEADER_SIZE = 16;
static constexpr uint16_t FORMAT_VERSION = 1;
/// Bounds of the optional `dashboardPassword`, an unknown key to older firmware (format stays 1).
static constexpr size_t DASHBOARD_PASSWORD_MIN = 8;
static constexpr size_t DASHBOARD_PASSWORD_MAX = 64;

/// Reads the per-device MQTT identity out of the `ciotcfg` partition and writes it into the MQTT
/// client before it connects.
///
/// Fail-closed: importing this component means the identity comes from flash, so an absent, corrupt
/// or incomplete record disables MQTT rather than letting the compiled placeholders reach a broker.
class CiotCfg : public Component {
 public:
  void setup() override;
  void dump_config() override;

  /// BUS (1000) rather than the default, because MQTT sets up at AFTER_WIFI (200) and ESPHome runs
  /// higher priorities first. Every value this writes must already be in place by then.
  float get_setup_priority() const override { return setup_priority::BUS; }

  bool is_loaded() const { return this->loaded_; }
  /// CRC of the record's payload: what identifies one flash of one record.
  uint32_t record_crc() const { return this->record_crc_; }
  /// The optional local dashboard password; generation 0 when the record carries none.
  const std::string &dashboard_password() const { return this->dashboard_password_; }
  uint32_t dashboard_password_generation() const { return this->dashboard_password_generation_; }
#ifdef USE_SETUP_WIFI
  /// The platform's Wi-Fi networks as of the last flash; version 0 when the record carries none.
  std::vector<setup_wifi::Network> take_wifi_networks() { return std::move(this->wifi_networks_); }
  uint32_t wifi_networks_version() const { return this->wifi_networks_version_; }
#endif

 protected:
  bool load_();
  bool apply_(const uint8_t *payload, size_t length);
  void load_dashboard_password_(JsonObject root);
#ifdef USE_SETUP_WIFI
  void load_wifi_networks_(JsonObject root);
#endif

  std::string client_id_;
  std::string host_;
  uint16_t port_{0};
  std::string ca_;
  bool loaded_{false};
  uint32_t record_crc_{0};
  std::string dashboard_password_;
  uint32_t dashboard_password_generation_{0};
#ifdef USE_SETUP_WIFI
  std::vector<setup_wifi::Network> wifi_networks_;
  uint32_t wifi_networks_version_{0};
#endif
};

extern CiotCfg *global_ciotcfg;  // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

}  // namespace esphome::ciotcfg

#endif  // USE_ESP32
