#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

#include "short_hmac.h"

namespace esphome::setup_bluetooth {

using Random = void (*)(uint8_t *bytes, size_t size);

/// The local password as PBKDF2-HMAC-SHA256 makes it: whoever records a proof pays ITERATIONS for each
/// password they try. It is a few seconds of work for the device, done a little at a time.
class PasswordKey {
 public:
  static constexpr uint32_t ITERATIONS = 10000;
  using Key = std::array<uint8_t, 32>;
  using Salt = std::array<uint8_t, 16>;

  explicit PasswordKey(Random random) : random_(random) {}

  void start(const char *password) {
    this->password_ = password;
    this->hmac_.emplace(std::span{reinterpret_cast<const uint8_t *>(this->password_.data()), this->password_.size()});
    this->random_(this->salt_.data(), this->salt_.size());
    // The salt and the number of the block, which is the first and only one.
    std::array<uint8_t, std::tuple_size_v<Salt> + 4> first{};
    std::copy(this->salt_.begin(), this->salt_.end(), first.begin());
    first.back() = 1;
    this->sum_ = this->last_ = this->hmac_->of(first);
    this->left_ = ITERATIONS - 1;
  }

  void work(uint32_t iterations) {
    for (uint32_t i = std::min(iterations, this->left_); i > 0; i--, this->left_--) {
      this->last_ = this->hmac_->of(this->last_);
      for (size_t at = 0; at < this->sum_.size(); at++)
        this->sum_[at] ^= this->last_[at];
    }
  }

  bool is_working() const { return this->left_ != 0; }
  bool is_of(const char *password) const { return this->hmac_.has_value() && this->password_ == password; }
  /// Nothing until the work is done.
  std::optional<Key> key() const {
    if (!this->hmac_.has_value() || this->is_working())
      return std::nullopt;
    return bytes_of(this->sum_);
  }
  const Salt &salt() const { return this->salt_; }

 protected:
  Random random_;
  std::string password_;
  std::optional<ShortHmac> hmac_;
  Salt salt_{};
  ShortHmac::Digest last_{};
  ShortHmac::Digest sum_{};
  uint32_t left_{0};
};

}  // namespace esphome::setup_bluetooth
