#include "setup_bluetooth.h"

#include <esp_gap_ble_api.h>
#include <esp_gatts_api.h>
#include <esp_heap_caps.h>

#include <algorithm>
#include <cstring>

#include "esphome/components/esp32_ble/ble.h"
#include "esphome/components/esp32_ble_server/ble_2902.h"
#include "esphome/components/esp32_ble_server/ble_server.h"
#include "esphome/components/local_password/local_password.h"
#include "esphome/components/setup_wifi/setup_wifi.h"
#include "esphome/components/wifi/wifi_component.h"
#include "esphome/core/application.h"
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"

namespace esphome::setup_bluetooth {

using esp32_ble::ESPBTUUID;
using esp32_ble_server::BLE2902;
using esp32_ble_server::BLECharacteristic;
using esp32_ble_server::BLEService;
using esp32_ble_server::global_ble_server;

static const char *const TAG = "setup_bluetooth";

// Improv over Bluetooth: https://www.improv-wifi.com/ble/
static constexpr char IMPROV_SERVICE[] = "00467768-6228-2272-4663-277478268000";
static constexpr char IMPROV_STATE[] = "00467768-6228-2272-4663-277478268001";
static constexpr char IMPROV_ERROR[] = "00467768-6228-2272-4663-277478268002";
static constexpr char IMPROV_COMMAND[] = "00467768-6228-2272-4663-277478268003";
static constexpr char IMPROV_ANSWER[] = "00467768-6228-2272-4663-277478268004";
static constexpr char IMPROV_CAPABILITIES[] = "00467768-6228-2272-4663-277478268005";
enum ImprovState : uint8_t { NEEDS_AUTHORIZATION = 1, PROVISIONING = 3, PROVISIONED = 4 };
enum ImprovError : uint8_t { NO_ERROR = 0, INVALID_COMMAND = 1, UNABLE_TO_CONNECT = 3, NOT_AUTHORIZED = 4 };

// The page that sends the Wi-Fi knows these too.
static constexpr char PROOF_SERVICE[] = "e62e2b3d-a0fc-4797-88e9-8c4fa40d2a3c";
static constexpr char PROOF_CHALLENGE[] = "e62e2b3e-a0fc-4797-88e9-8c4fa40d2a3c";
static constexpr char PROOF_ANSWER[] = "e62e2b3f-a0fc-4797-88e9-8c4fa40d2a3c";
static constexpr char PROOF_RESULT[] = "e62e2b40-a0fc-4797-88e9-8c4fa40d2a3c";

static constexpr uint32_t CHECK_INTERVAL_MS = 1000;
static constexpr uint32_t CONNECT_MS = 30000;
static constexpr uint32_t MEMORY_RETRY_MS = 30000;
/// There is one connection: a phone that forgets to leave would keep everybody else out.
static constexpr uint32_t MAX_VISIT_MS = 120000;
/// How long each loop works on the password key: the rest of the firmware keeps running meanwhile.
static constexpr uint32_t KEY_WORK_MS = 5;
/// Bluetooth takes up to 50 KB with a phone connected; the rest is for the firmware.
static constexpr size_t MIN_FREE_MEMORY = 80 * 1024;

static constexpr auto SAYS = BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY;

template<typename T> static void say(BLECharacteristic *characteristic, T value) {
  characteristic->set_value({static_cast<uint8_t>(value)});
  characteristic->notify();
}

static const char *local_password_now() {
  auto *local = local_password::global_local_password;
  return local == nullptr ? nullptr : local->password();
}

static void make_random(uint8_t *bytes, size_t size) { random_bytes(bytes, size); }

SetupBluetooth::SetupBluetooth() : key_(make_random), permission_(make_random) {}

void SetupBluetooth::setup() {
  this->create_services_();
  this->show_lock_();
  global_ble_server->on_connect([this](uint16_t connection) { this->on_connect_(connection); });
  global_ble_server->on_disconnect([this](uint16_t connection) { this->on_disconnect_(connection); });
  this->power_.start(wifi::global_wifi_component->has_sta(), millis());
  this->set_interval("check", CHECK_INTERVAL_MS, [this]() { this->check_(); });
}

void SetupBluetooth::create_services_() {
  auto add = [](BLEService *service, const char *uuid, uint32_t properties) {
    // What a phone writes is never readable: ESPHome would give the Wi-Fi password to the next one.
    const bool writes = (properties & BLECharacteristic::PROPERTY_WRITE) != 0;
    auto *characteristic = service->create_characteristic(ESPBTUUID::from_raw(uuid), properties,
                                                          writes ? ESP_GATT_PERM_WRITE : ESP_GATT_PERM_READ);
    if ((properties & BLECharacteristic::PROPERTY_NOTIFY) != 0)
      characteristic->add_descriptor(new BLE2902());  // NOLINT(cppcoreguidelines-owning-memory)
    return characteristic;
  };
  this->improv_ = global_ble_server->create_service(ESPBTUUID::from_raw(IMPROV_SERVICE));
  this->state_ = add(this->improv_, IMPROV_STATE, SAYS);
  this->error_ = add(this->improv_, IMPROV_ERROR, SAYS);
  this->answer_ = add(this->improv_, IMPROV_ANSWER, SAYS);
  add(this->improv_, IMPROV_CAPABILITIES, BLECharacteristic::PROPERTY_READ)->set_value({0});
  add(this->improv_, IMPROV_COMMAND, BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR)
      ->on_write([this](std::span<const uint8_t> piece, uint16_t connection) { this->take_wifi_(piece, connection); });

  this->password_proof_ = global_ble_server->create_service(ESPBTUUID::from_raw(PROOF_SERVICE));
  this->challenge_ = add(this->password_proof_, PROOF_CHALLENGE, BLECharacteristic::PROPERTY_READ);
  this->result_ = add(this->password_proof_, PROOF_RESULT, SAYS);
  this->result_->on_read([this](uint16_t) {
    // A page still connected when the lock ends reads it before it tries again.
    if (this->result_->get_value()[0] == static_cast<uint8_t>(ProofResult::LOCKED))
      this->show_lock_();
  });
  add(this->password_proof_, PROOF_ANSWER, BLECharacteristic::PROPERTY_WRITE)
      ->on_write([this](std::span<const uint8_t> piece, uint16_t connection) { this->take_proof_(piece, connection); });
}

void SetupBluetooth::loop() {
  this->prepare_key_();
  if (!global_ble_server->is_running()) {
    this->ready_ = false;
    return;
  }
  if (this->ready_)
    return;
  this->ready_ = true;
  for (auto *service : {this->improv_, this->password_proof_}) {
    // Each call adds one characteristic. ESPHome 2026.11 leaves this to us when Bluetooth comes back.
    if (service->is_created())
      service->start();
    this->ready_ &= service->is_running();
  }
  if (this->ready_) {
    ESP_LOGI(TAG, "Ready to take a Wi-Fi over Bluetooth");
    this->advertise_();
  }
}

void SetupBluetooth::prepare_key_() {
  if (!this->key_.is_working())
    return;
  const uint32_t start = millis();
  while (this->key_.is_working() && millis() - start < KEY_WORK_MS)
    this->key_.work(50);
  if (this->key_.is_working())
    return;
  ESP_LOGD(TAG, "Password key ready");
  this->show_challenge_();
}

void SetupBluetooth::check_() {
  this->follow_wifi_();
  auto *ble = esp32_ble::global_ble;
  if (ble->is_failed())
    return;
  const char *password = local_password_now();
  this->wanted_ = this->power_.is_on(wifi::global_wifi_component->is_connected(), password != nullptr, millis());
  if (this->wanted_ && !this->key_.is_of(password))
    this->key_.start(password);
  if (!ble->is_active()) {
    if (this->wanted_ && !this->key_.is_working() && this->has_memory_())
      ble->enable();
  } else if (global_ble_server->get_connected_client_count() == 0) {
    if (!this->wanted_)
      ble->disable();
  } else if (!this->wanted_ || millis() - this->visit_since_ >= MAX_VISIT_MS) {
    // Turned off with a phone connected, the stack holds the whole device for 5 seconds.
    esp_ble_gatts_close(global_ble_server->get_gatts_if(), global_ble_server->get_clients()[0]);
  }
}

bool SetupBluetooth::has_memory_() {
  if (this->low_memory_ && millis() - this->memory_checked_at_ < MEMORY_RETRY_MS)
    return false;
  this->memory_checked_at_ = millis();
  const size_t free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  const bool was_low = this->low_memory_;
  this->low_memory_ = free < MIN_FREE_MEMORY;
  if (this->low_memory_ && !was_low)
    ESP_LOGW(TAG, "Bluetooth stays off: %u bytes of memory free", static_cast<unsigned>(free));
  return !this->low_memory_;
}

// Not through ESPHome, which cuts the name to 20 bytes: by it the page finds the device's password.
void SetupBluetooth::advertise_() {
  static constexpr size_t MAX_PACKET = 31;
  const auto &name = App.get_name();
  esp_ble_gap_set_device_name(name.c_str());

  const esp_bt_uuid_t service = ESPBTUUID::from_raw(IMPROV_SERVICE).get_uuid();
  uint8_t packet[5 + ESP_UUID_LEN_128] = {2, ESP_BLE_AD_TYPE_FLAG,
                                          ESP_BLE_ADV_FLAG_GEN_DISC | ESP_BLE_ADV_FLAG_BREDR_NOT_SPT,
                                          1 + ESP_UUID_LEN_128, ESP_BLE_AD_TYPE_128SRV_CMPL};
  memcpy(packet + 5, service.uuid.uuid128, ESP_UUID_LEN_128);
  esp_ble_gap_config_adv_data_raw(packet, sizeof(packet));

  uint8_t scan_answer[MAX_PACKET];
  const size_t length = std::min(name.length(), MAX_PACKET - 2);
  scan_answer[0] = 1 + length;
  scan_answer[1] = length < name.length() ? ESP_BLE_AD_TYPE_NAME_SHORT : ESP_BLE_AD_TYPE_NAME_CMPL;
  memcpy(scan_answer + 2, name.c_str(), length);
  esp_ble_gap_config_scan_rsp_data_raw(scan_answer, 2 + length);

  esp_ble_adv_params_t params{};
  params.adv_int_min = 0x20;
  params.adv_int_max = 0x40;
  params.adv_type = ADV_TYPE_IND;
  params.own_addr_type = BLE_ADDR_TYPE_PUBLIC;
  params.channel_map = ADV_CHNL_ALL;
  params.adv_filter_policy = ADV_FILTER_ALLOW_SCAN_ANY_CON_ANY;
  esp_ble_gap_start_advertising(&params);
}

void SetupBluetooth::on_connect_(uint16_t connection) {
  this->visit_since_ = millis();
  this->permission_.connected(connection);
  this->show_challenge_();
  this->show_lock_();
  this->state_->set_value({NEEDS_AUTHORIZATION});
  this->error_->set_value({NO_ERROR});
  this->answer_->set_value({});
}

void SetupBluetooth::on_disconnect_(uint16_t connection) {
  this->permission_.disconnected(connection);
  if (this->sender_ == connection)
    this->answers_ = false;
  if (this->wanted_)
    this->advertise_();
}

void SetupBluetooth::show_challenge_() {
  const auto &salt = this->key_.salt();
  const auto &challenge = this->permission_.challenge();
  std::vector<uint8_t> value(salt.begin(), salt.end());
  value.insert(value.end(), challenge.begin(), challenge.end());
  this->challenge_->set_value(std::move(value));
}

void SetupBluetooth::show_lock_() {
  const bool locked = this->permission_.is_locked(millis());
  this->result_->set_value({static_cast<uint8_t>(locked ? ProofResult::LOCKED : ProofResult::WAITING)});
}

void SetupBluetooth::take_proof_(std::span<const uint8_t> piece, uint16_t connection) {
  const ProofResult result = this->permission_.take_proof(connection, piece, this->key_.key(), millis());
  if (result == ProofResult::WAITING)
    return;
  // Before the result: the page reads it as soon as it is told.
  this->show_challenge_();
  say(this->result_, result);
}

void SetupBluetooth::take_wifi_(std::span<const uint8_t> piece, uint16_t connection) {
  setup_wifi::Network network{};
  switch (this->permission_.take_wifi(connection, piece, network, millis())) {
    case WifiAnswer::INCOMPLETE:
      return;
    case WifiAnswer::INVALID:
      say(this->error_, INVALID_COMMAND);
      return;
    case WifiAnswer::NOT_AUTHORIZED:
      ESP_LOGW(TAG, "Refused a Wi-Fi from a phone that did not prove the local password");
      say(this->error_, NOT_AUTHORIZED);
      return;
    case WifiAnswer::TAKEN:
      break;
  }
  ESP_LOGI(TAG, "Trying the Wi-Fi sent over Bluetooth");
  this->target_ = network;
  this->trying_ = true;
  this->tried_at_ = millis();
  this->sender_ = connection;
  this->answers_ = true;
  this->error_->set_value({NO_ERROR});
  say(this->state_, PROVISIONING);
  setup_wifi::global_setup_wifi->try_network(network);
}

void SetupBluetooth::follow_wifi_() {
  if (!this->trying_)
    return;
  const bool joined = setup_wifi::global_setup_wifi->is_joined(this->target_);
  if (!joined && millis() - this->tried_at_ < CONNECT_MS)
    return;
  this->trying_ = false;
  if (joined) {
    ESP_LOGI(TAG, "Connected");
  } else {
    ESP_LOGW(TAG, "Could not connect");
    setup_wifi::global_setup_wifi->restore_networks(this->target_);
  }
  this->target_ = {};
  if (!this->answers_)
    return;
  if (joined) {
    say(this->state_, PROVISIONED);
    // The command it answers, no data, checksum.
    this->answer_->set_value({1, 0, 1});
    this->answer_->notify();
  } else {
    say(this->error_, UNABLE_TO_CONNECT);
    say(this->state_, NEEDS_AUTHORIZATION);
  }
}

void SetupBluetooth::dump_config() {
  ESP_LOGCONFIG(TAG,
                "Setup over Bluetooth:\n"
                "  Local password: %s",
                YESNO(local_password_now() != nullptr));
}

}  // namespace esphome::setup_bluetooth
