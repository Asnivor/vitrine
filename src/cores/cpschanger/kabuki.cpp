// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Nicola Salmoria
// Derived from: MAME @ db241df3f0 src/mame/shared/kabuki.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/cpschanger/kabuki.h"

#include <bit>
#include <cstddef>

namespace vitrine::cores::cpschanger {
namespace {

// Each pair of bits changes places if the bit of `select` that its digit of the key names is set. The digits are for
// the lowest pair first, or for the highest.
std::uint8_t swap_pairs(std::uint8_t value, std::uint32_t key, unsigned select, bool highest_first) {
  unsigned result = value;
  for (unsigned pair = 0; pair < 4; ++pair) {
    const unsigned digit = key >> 4 * (highest_first ? 3 - pair : pair) & 7;
    if ((select >> digit & 1) != 0) {
      const unsigned low = pair * 2;
      const unsigned bits = result >> low & 3;
      result = (result & ~(3U << low)) | ((bits << 1 | bits >> 1) & 3) << low;
    }
  }
  return static_cast<std::uint8_t>(result);
}

std::uint8_t decode(std::uint8_t value, const KabukiKey& key, unsigned select) {
  const unsigned low = select & 0xFF;
  const unsigned high = select >> 8 & 0xFF;
  value = std::rotl(swap_pairs(value, key.swaps1, low, false), 1);
  value = swap_pairs(value, key.swaps1 >> 16, low, true);
  value = std::rotl(static_cast<std::uint8_t>(value ^ key.flips), 1);
  value = std::rotl(swap_pairs(value, key.swaps2, high, true), 1);
  return swap_pairs(value, key.swaps2 >> 16, high, false);
}

} // namespace

void decode_kabuki(std::span<const std::uint8_t> rom, const KabukiKey& key, std::span<std::uint8_t> opcodes,
                   std::span<std::uint8_t> data) {
  for (std::size_t at = 0; at < rom.size(); ++at) {
    const auto address = static_cast<unsigned>(at);
    opcodes[at] = decode(rom[at], key, address + key.address);
    data[at] = decode(rom[at], key, (address ^ 0x1FC0) + key.address + 1);
  }
}

} // namespace vitrine::cores::cpschanger
