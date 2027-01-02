// Runs the Bluetooth permission and its on/off rule for test_bluetooth.py. One tab-separated command per
// line, one answer per line. The "random" bytes count up from zero.
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "password_key.h"
#include "power_rule.h"
#include "wifi_permission.h"

using namespace esphome::setup_bluetooth;

static std::vector<uint8_t> from_hex(const std::string &text) {
  std::vector<uint8_t> bytes;
  for (size_t i = 0; i + 1 < text.size(); i += 2)
    bytes.push_back(std::stoi(text.substr(i, 2), nullptr, 16));
  return bytes;
}

static std::string to_hex(const uint8_t *bytes, size_t size) {
  static const char DIGITS[] = "0123456789abcdef";
  std::string text;
  for (size_t i = 0; i < size; i++)
    text += {DIGITS[bytes[i] >> 4], DIGITS[bytes[i] & 15]};
  return text;
}

static void count_up(uint8_t *bytes, size_t size) {
  static uint8_t next = 0;
  for (size_t i = 0; i < size; i++)
    bytes[i] = next++;
}

int main() {
  static const char *const PROOF[] = {"waiting", "accepted", "refused", "locked"};
  static const char *const WIFI[] = {"incomplete", "taken", "invalid", "not authorized"};
  WifiPermission permission(count_up);
  PowerRule power;
  PasswordKey key(count_up);
  std::string line;
  while (std::getline(std::cin, line)) {
    std::istringstream stream(line);
    std::vector<std::string> word;
    for (std::string item; std::getline(stream, item, '\t');)
      word.push_back(item);
    const auto number = [&word](size_t i) { return static_cast<uint32_t>(std::stoul(word.at(i))); };
    if (word[0] == "connect") {
      permission.connected(number(1));
      std::cout << to_hex(permission.challenge().data(), permission.challenge().size());
    } else if (word[0] == "disconnect") {
      permission.disconnected(number(1));
      std::cout << "ok";
    } else if (word[0] == "proof") {  // connection, now, bytes, key
      const auto bytes = from_hex(word.at(3));
      std::optional<PasswordKey::Key> proof_key;
      if (word.size() > 4)
        std::ranges::copy(from_hex(word[4]), proof_key.emplace().begin());
      std::cout << PROOF[static_cast<int>(permission.take_proof(number(1), bytes, proof_key, number(2)))] << ' '
                << to_hex(permission.challenge().data(), permission.challenge().size());
    } else if (word[0] == "hmac") {  // key, message
      const auto digest = bytes_of(ShortHmac(from_hex(word.at(1))).of(from_hex(word.size() > 2 ? word[2] : "")));
      std::cout << to_hex(digest.data(), digest.size());
    } else if (word[0] == "key") {  // password
      key.start(word.at(1).c_str());
      std::cout << to_hex(key.salt().data(), key.salt().size());
    } else if (word[0] == "work") {  // iterations
      key.work(number(1));
      const auto made = key.key();
      std::cout << (made ? to_hex(made->data(), made->size()) : "working");
    } else if (word[0] == "key of") {  // password
      std::cout << (key.is_of(word.at(1).c_str()) ? "yes" : "no");
    } else if (word[0] == "wifi") {  // connection, now, bytes
      esphome::setup_wifi::Network network{};
      const auto bytes = word.size() > 3 ? from_hex(word[3]) : std::vector<uint8_t>{};
      std::cout << WIFI[static_cast<int>(permission.take_wifi(number(1), bytes, network, number(2)))];
      if (network.ssid[0] != '\0')
        std::cout << ' ' << network.ssid << '|' << network.password;
    } else if (word[0] == "locked") {
      std::cout << (permission.is_locked(number(1)) ? "yes" : "no");
    } else if (word[0] == "boot") {  // knows a network, now
      power.start(number(1) != 0, number(2));
      std::cout << "ok";
    } else if (word[0] == "power") {  // connected, has a password, now
      std::cout << (power.is_on(number(1) != 0, number(2) != 0, number(3)) ? "on" : "off");
    }
    std::cout << std::endl;
  }
}
