// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine {

// The checksum of zip archives and of the lists of ROMs: the polynomial 04C11DB7h, the lowest bit first.
[[nodiscard]] inline std::uint32_t crc32(std::span<const std::uint8_t> bytes) {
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
  std::uint32_t sum = 0xFFFFFFFF;
  for (const std::uint8_t byte : bytes) {
    sum = kTable[(sum ^ byte) & 0xFF] ^ sum >> 8;
  }
  return ~sum;
}

} // namespace vitrine
