#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

#include "esphome/components/setup_wifi/networks.h"

namespace esphome::setup_bluetooth {

/// As the page reads them.
enum class ProofResult : uint8_t { WAITING = 0, ACCEPTED = 1, REFUSED = 2, LOCKED = 3 };

enum class WifiAnswer { INCOMPLETE, TAKEN, INVALID, NOT_AUTHORIZED };

/// Which connection may send a Wi-Fi. A connection earns it by proving that it knows the device's local
/// password, for one Wi-Fi and a few seconds. It knows no Bluetooth: its owner says what arrived.
class WifiPermission {
 public:
  static constexpr uint32_t PERMISSION_MS = 10000;
  static constexpr uint32_t LOCK_MS = 60000;
  static constexpr uint8_t MAX_REFUSALS = 5;
  static constexpr std::string_view PROOF_CONTEXT = "criotive-wifi-setup-v1";
  static constexpr size_t PROOF_SIZE = 32;

  using Challenge = std::array<uint8_t, 16>;
  using Random = void (*)(uint8_t *bytes, size_t size);
  /// HMAC-SHA256; `digest` takes PROOF_SIZE bytes.
  using Hmac = void (*)(const char *key, const uint8_t *message, size_t size, uint8_t *digest);

  WifiPermission(Random random, Hmac hmac) : random_(random), hmac_(hmac) {}

  void connected(uint16_t connection) {
    // The number may be the one of a connection whose end was missed.
    this->disconnected(connection);
    this->proof_size_ = 0;
    this->renew_challenge_();
  }

  void disconnected(uint16_t connection) {
    if (this->allowed_ == connection)
      this->end_();
    if (this->proving_ == connection)
      this->proof_size_ = 0;
  }

  /// WAITING until the proof is whole. After any other result there is a new challenge.
  ProofResult take_proof(uint16_t connection, std::span<const uint8_t> piece, const char *password, uint32_t now) {
    if (this->proving_ != connection)
      this->proof_size_ = 0;
    this->proving_ = connection;
    const size_t fits = std::min(piece.size(), PROOF_SIZE - this->proof_size_);
    std::copy_n(piece.begin(), fits, this->proof_.begin() + this->proof_size_);
    this->proof_size_ += fits;
    if (this->proof_size_ < PROOF_SIZE)
      return ProofResult::WAITING;

    const bool right = fits == piece.size() && password != nullptr && this->is_proof_of_(password);
    this->proof_size_ = 0;
    this->renew_challenge_();
    if (this->allowed_ == connection)
      this->end_();
    if (this->is_locked(now))
      return ProofResult::LOCKED;
    if (right) {
      this->refusals_ = 0;
      this->end_();
      this->allowed_ = connection;
      this->allowed_at_ = now;
      return ProofResult::ACCEPTED;
    }
    this->refused_at_ = now;
    return ++this->refusals_ == MAX_REFUSALS ? ProofResult::LOCKED : ProofResult::REFUSED;
  }

  /// Counts again from zero after the lock: a page that tries an old password first could never enter.
  bool is_locked(uint32_t now) {
    if (this->refusals_ == MAX_REFUSALS && now - this->refused_at_ >= LOCK_MS)
      this->refusals_ = 0;
    return this->refusals_ == MAX_REFUSALS;
  }

  /// A piece of Improv's command that sends a Wi-Fi. `network` is written when it is TAKEN.
  WifiAnswer take_wifi(uint16_t connection, std::span<const uint8_t> piece, setup_wifi::Network &network,
                       uint32_t now) {
    if (this->allowed_ == connection && now - this->allowed_at_ >= PERMISSION_MS)
      this->end_();
    if (this->allowed_ != connection)
      return WifiAnswer::NOT_AUTHORIZED;
    const bool fits = piece.size() <= this->command_.size() - this->command_size_;
    if (fits) {
      std::copy(piece.begin(), piece.end(), this->command_.begin() + this->command_size_);
      this->command_size_ += piece.size();
      if (this->command_size_ < 2 || this->command_size_ < size_t{3} + this->command_[1])
        return WifiAnswer::INCOMPLETE;
    }
    const bool taken = fits && this->read_command_(network);
    this->end_();
    return taken ? WifiAnswer::TAKEN : WifiAnswer::INVALID;
  }

  const Challenge &challenge() const { return this->challenge_; }

 protected:
  static constexpr uint16_t NOBODY = 0xFFFF;
  static constexpr uint8_t SEND_WIFI = 0x01;
  /// Command, size, a name and a password of the longest with their sizes, checksum.
  static constexpr size_t MAX_COMMAND = 3 + 1 + 32 + 1 + 63;

  void end_() {
    this->allowed_ = NOBODY;
    this->command_size_ = 0;
  }

  void renew_challenge_() { this->random_(this->challenge_.data(), this->challenge_.size()); }

  bool is_proof_of_(const char *password) const {
    std::array<uint8_t, PROOF_CONTEXT.size() + std::tuple_size_v<Challenge>> message;
    std::copy(this->challenge_.begin(), this->challenge_.end(),
              std::copy(PROOF_CONTEXT.begin(), PROOF_CONTEXT.end(), message.begin()));
    std::array<uint8_t, PROOF_SIZE> expected;
    this->hmac_(password, message.data(), message.size(), expected.data());
    // Every byte is read: how long it takes tells nothing.
    uint8_t difference = 0;
    for (size_t i = 0; i < PROOF_SIZE; i++)
      difference |= expected[i] ^ this->proof_[i];
    return difference == 0;
  }

  /// Not the Improv library's parser: it never returns for the longest sizes, and reads past the end.
  bool read_command_(setup_wifi::Network &network) const {
    const auto &command = this->command_;
    const size_t size = command[1];
    uint8_t sum = 0;
    for (size_t i = 0; i < size + 2; i++)
      sum += command[i];
    if (this->command_size_ != size + 3 || command[0] != SEND_WIFI || command[size + 2] != sum)
      return false;
    const size_t name = command[2];
    if (name + 2 > size || name + 2 + command[3 + name] != size)
      return false;
    const auto *text = reinterpret_cast<const char *>(command.data());
    return setup_wifi::make_network({text + 3, name}, {text + 4 + name, size - name - 2}, network);
  }

  Random random_;
  Hmac hmac_;
  Challenge challenge_{};

  std::array<uint8_t, PROOF_SIZE> proof_{};
  size_t proof_size_{0};
  uint16_t proving_{NOBODY};
  uint8_t refusals_{0};
  uint32_t refused_at_{0};

  uint16_t allowed_{NOBODY};
  uint32_t allowed_at_{0};
  std::array<uint8_t, MAX_COMMAND> command_{};
  size_t command_size_{0};
};

}  // namespace esphome::setup_bluetooth
