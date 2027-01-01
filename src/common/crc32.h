// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine {

// The checksum of zip archives and of the lists of ROMs: the polynomial 04C11DB7h, the lowest bit first.
// The sum that zip archives and lists of ROMs have, for data that comes in parts.
class Crc32 {
public:
  void update(std::span<const std::uint8_t> bytes) {
    for (const std::uint8_t byte : bytes) {
      sum_ = kTable[(sum_ ^ byte) & 0xFF] ^ sum_ >> 8;
    }
  }
  [[nodiscard]] std::uint32_t value() const { return ~sum_; }

private:
  static constexpr auto kTable = [] {
    std::array<std::uint32_t, 256> table{};
    for (std::uint32_t value = 0; value < 256; ++value) {
      std::uint32_t rest = value;
      for (int bit = 0; bit < 8; ++bit) {
        rest = (rest & 1) != 0 ? 0xEDB88320U ^ rest >> 1 : rest >> 1;
      }
      table[value] = rest;
    }
    return table;
  }();
  std::uint32_t sum_ = 0xFFFFFFFF;
};

[[nodiscard]] inline std::uint32_t crc32(std::span<const std::uint8_t> bytes) {
  Crc32 sum;
  sum.update(bytes);
  return sum.value();
}

} // namespace vitrine
