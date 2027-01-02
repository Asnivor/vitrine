// SPDX-License-Identifier: ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ e4500a5579214f1236e09016e2267b181cdbb859 mia/medium/nintendo-64.cpp, ares/n64/cic/{cic,commands}.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/n64/cartridge.h"

#include <array>
#include <bit>

namespace vitrine::cores::n64 {
namespace {

std::uint32_t multiply(std::uint32_t value, std::uint32_t factor, std::uint32_t iteration) {
  const auto product = static_cast<std::uint64_t>(value) * (factor == 0 ? iteration : factor);
  const auto difference = static_cast<std::uint32_t>(product >> 32) - static_cast<std::uint32_t>(product);
  return difference == 0 ? value : difference;
}

// IPL2 processes 1008 big-endian words in DMEM. The final iteration
// updates only the accumulators which do not need a following word.
std::uint64_t checksum_ipl3(std::span<const std::uint8_t> bytes, std::uint32_t seed) {
  constexpr std::uint32_t kMultiplier = 0x6c078965;
  std::array<std::uint32_t, 1008> words{};
  for (std::size_t i = 0; i < words.size(); ++i) {
    for (unsigned j = 0; j < 4; ++j) {
      words[i] = (words[i] << 8) | bytes[i * 4 + j];
    }
  }
  std::array<std::uint32_t, 16> state{};
  state.fill((kMultiplier * seed + 1) ^ words.front());
  auto previous = words.front();
  for (std::uint32_t step = 1; step <= words.size(); ++step) {
    const auto value = words[step - 1];
    const int low = static_cast<int>(previous & 31);
    const int high = static_cast<int>(previous >> 27);
    const auto right = std::rotr(value, low);
    const auto left = std::rotl(value, high);
    state[0] += multiply(1007 - step, value, step);
    state[1] = multiply(state[1], value, step);
    state[2] ^= value;
    state[3] += multiply(value + 5, kMultiplier, step);
    state[4] += right;
    state[5] += left;
    state[6] = value < state[6] ? (state[3] + state[6]) ^ (value + step) : (state[4] + value) ^ state[6];
    state[7] = multiply(state[7], std::rotl(value, low), step);
    state[8] = multiply(state[8], std::rotr(value, high), step);
    state[9] = previous < value ? multiply(state[9], value, step) : state[9] + value;
    if (step == words.size()) {
      break;
    }
    const auto next = words[step];
    const int shift = static_cast<int>(value & 31);
    state[10] = multiply(state[10] + value, next, step);
    state[11] = multiply(state[11] ^ value, next, step);
    state[12] += state[8] ^ value;
    state[13] += std::rotr(value, shift) + std::rotr(next, static_cast<int>(next & 31));
    state[14] = multiply(multiply(state[14], right, step), std::rotr(next, shift), step);
    state[15] = multiply(multiply(state[15], left, step), std::rotl(next, static_cast<int>(value >> 27)), step);
    previous = value;
  }

  std::array<std::uint32_t, 4> sum{};
  sum.fill(state[0]);
  for (std::uint32_t i = 0; i < state.size(); ++i) {
    const auto value = state[i];
    sum[0] += std::rotr(value, static_cast<int>(value & 31));
    sum[1] = value < sum[0] ? sum[1] + value : multiply(sum[1], value, i);
    const bool equal_bits = (value & 3) == 0 || (value & 3) == 3;
    sum[2] = equal_bits ? sum[2] + value : multiply(sum[2], value, i);
    sum[3] = (value & 1) != 0 ? sum[3] ^ value : multiply(sum[3], value, i);
  }
  const auto upper = multiply(sum[0], sum[1], 16) & 0xffff;
  return (static_cast<std::uint64_t>(upper) << 32) | (sum[2] ^ sum[3]);
}
} // namespace

void Cartridge::identify(bool pal) {
  struct Signature {
    int ntsc;
    int pal;
    std::uint64_t checksum;
  };
  constexpr Signature kKnown[]{
      {6102, 7101, 0xa536c0f1d859}, {6101, 6101, 0x45cc73ee317a}, {7102, 7102, 0x44160ec5d9af},
      {6103, 7103, 0x586fd4709867}, {6105, 7105, 0x8618a45bc2d3}, {6106, 7106, 0x2bbad4e6eb74},
      {8303, 8303, 0x32b294e2ab90}, {8401, 8401, 0x6ee8d9e84970}, {5167, 5167, 0x083c6c77e0b1},
  };
  const auto boot = bytes().subspan(64, 4032);
  int last_seed = -1;
  std::uint64_t homebrew = 0;
  for (const auto& signature : kKnown) {
    cic_ = pal ? signature.pal : signature.ntsc;
    if (last_seed != seed()) {
      last_seed = seed();
      checksum_ = checksum_ipl3(boot, seed());
      if (last_seed == 0x3f) {
        homebrew = checksum_;
      }
    }
    if (checksum_ == signature.checksum) {
      return;
    }
  }
  // Homebrew board with its own IPL3 and the standard pair of seeds.
  cic_ = pal ? 7101 : 6102;
  checksum_ = homebrew;
}

void Cartridge::challenge(std::span<std::uint8_t, 15> packet, bool cic_6105) {
  constexpr unsigned kNext[2][16] = {
      {4, 7, 10, 7, 14, 5, 14, 1, 12, 15, 8, 15, 6, 3, 6, 9},
      {4, 1, 10, 7, 14, 5, 14, 1, 12, 9, 8, 5, 6, 3, 12, 9},
  };
  unsigned key = 11;
  bool bank = false;
  for (auto& byte : packet) {
    if (!cic_6105) {
      byte ^= 0xff;
      continue;
    }
    // The CIC sees the high nibble first. Each result selects the key
    // for the next nibble and the table used on the following lookup.
    unsigned reply = 0;
    for (int shift : {4, 0}) {
      const auto digit = (key + 5u * (byte >> shift)) & 15;
      reply = (reply << 4) | digit;
      key = kNext[bank][digit];
      const bool negative = digit >= 8;
      const auto magnitude = negative ? 15 - digit : digit;
      if (bank && (digit == 1 || digit == 9)) {
        bank = true;
      } else if (bank && (digit == 11 || digit == 14)) {
        bank = false;
      } else {
        bank = negative != (magnitude % 3 != 1);
      }
    }
    byte = static_cast<std::uint8_t>(reply);
  }
}

} // namespace vitrine::cores::n64
