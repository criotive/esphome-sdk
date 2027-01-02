#pragma once

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>

namespace esphome::setup_bluetooth {

/// HMAC-SHA256 for a key of up to 64 bytes and a message of up to 55, which fits one SHA-256 block. With the
/// key's two blocks done once, each message costs two more: ESPHome's own takes an ESP32 four times as long.
class ShortHmac {
 public:
  /// 32 bytes, as the big-endian words SHA-256 works with.
  using Digest = std::array<uint32_t, 8>;
  static constexpr size_t MAX_MESSAGE = 55;

  explicit ShortHmac(std::span<const uint8_t> key) : inner_(INITIAL), outer_(INITIAL) {
    Block inner{}, outer{};
    for (size_t i = 0; i < key.size(); i++)
      put(inner, i, key[i]);
    for (size_t i = 0; i < inner.size(); i++) {
      outer[i] = inner[i] ^ 0x5C5C5C5C;
      inner[i] ^= 0x36363636;
    }
    compress(this->inner_, inner);
    compress(this->outer_, outer);
  }

  Digest of(std::span<const uint8_t> message) const {
    Block block{};
    for (size_t i = 0; i < message.size(); i++)
      put(block, i, message[i]);
    return this->finish_(block, message.size());
  }

  Digest of(const Digest &message) const { return this->finish_(block_of(message), sizeof(Digest)); }

 protected:
  using Block = std::array<uint32_t, 16>;

  static void put(Block &block, size_t at, uint8_t byte) { block[at / 4] |= uint32_t{byte} << (24 - 8 * (at % 4)); }

  static Block block_of(const Digest &digest) {
    Block block{};
    for (size_t i = 0; i < digest.size(); i++)
      block[i] = digest[i];
    return block;
  }

  /// SHA-256's padding: a one, zeros, and the size in bits, which counts the key's block too.
  static void pad(Block &block, size_t size) {
    put(block, size, 0x80);
    block.back() = 8 * (sizeof(Block) + size);
  }

  Digest finish_(Block message, size_t size) const {
    pad(message, size);
    Digest inner = this->inner_;
    compress(inner, message);
    Block last = block_of(inner);
    pad(last, sizeof(Digest));
    Digest outer = this->outer_;
    compress(outer, last);
    return outer;
  }

  /// One block of SHA-256 (FIPS 180-4, 6.2.2). Built for speed: the firmware is built for size.
  [[gnu::optimize("O2")]] static void compress(Digest &state, Block w) {
    auto [a, b, c, d, e, f, g, h] = state;
    for (size_t i = 0; i < ROUNDS.size(); i++) {
      if (i >= w.size()) {
        const uint32_t x = w[(i + 1) % 16], y = w[(i + 14) % 16];
        w[i % 16] += (std::rotr(x, 7) ^ std::rotr(x, 18) ^ (x >> 3)) + w[(i + 9) % 16] +
                     (std::rotr(y, 17) ^ std::rotr(y, 19) ^ (y >> 10));
      }
      const uint32_t t1 = h + (std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25)) + ((e & f) ^ (~e & g)) +
                          ROUNDS[i] + w[i % 16];
      const uint32_t t2 = (std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
      h = g;
      g = f;
      f = e;
      e = d + t1;
      d = c;
      c = b;
      b = a;
      a = t1 + t2;
    }
    const Digest worked = {a, b, c, d, e, f, g, h};
    for (size_t i = 0; i < state.size(); i++)
      state[i] += worked[i];
  }

  static constexpr Digest INITIAL = {0x6A09E667, 0xBB67AE85, 0x3C6EF372, 0xA54FF53A,
                                     0x510E527F, 0x9B05688C, 0x1F83D9AB, 0x5BE0CD19};
  static constexpr std::array<uint32_t, 64> ROUNDS = {
      0x428A2F98, 0x71374491, 0xB5C0FBCF, 0xE9B5DBA5, 0x3956C25B, 0x59F111F1, 0x923F82A4, 0xAB1C5ED5,
      0xD807AA98, 0x12835B01, 0x243185BE, 0x550C7DC3, 0x72BE5D74, 0x80DEB1FE, 0x9BDC06A7, 0xC19BF174,
      0xE49B69C1, 0xEFBE4786, 0x0FC19DC6, 0x240CA1CC, 0x2DE92C6F, 0x4A7484AA, 0x5CB0A9DC, 0x76F988DA,
      0x983E5152, 0xA831C66D, 0xB00327C8, 0xBF597FC7, 0xC6E00BF3, 0xD5A79147, 0x06CA6351, 0x14292967,
      0x27B70A85, 0x2E1B2138, 0x4D2C6DFC, 0x53380D13, 0x650A7354, 0x766A0ABB, 0x81C2C92E, 0x92722C85,
      0xA2BFE8A1, 0xA81A664B, 0xC24B8B70, 0xC76C51A3, 0xD192E819, 0xD6990624, 0xF40E3585, 0x106AA070,
      0x19A4C116, 0x1E376C08, 0x2748774C, 0x34B0BCB5, 0x391C0CB3, 0x4ED8AA4A, 0x5B9CCA4F, 0x682E6FF3,
      0x748F82EE, 0x78A5636F, 0x84C87814, 0x8CC70208, 0x90BEFFFA, 0xA4506CEB, 0xBEF9A3F7, 0xC67178F2};

  Digest inner_;
  Digest outer_;
};

/// The bytes of a digest, in order.
inline std::array<uint8_t, 32> bytes_of(const ShortHmac::Digest &digest) {
  std::array<uint8_t, 32> bytes;
  for (size_t i = 0; i < bytes.size(); i++)
    bytes[i] = digest[i / 4] >> (24 - 8 * (i % 4));
  return bytes;
}

}  // namespace esphome::setup_bluetooth
