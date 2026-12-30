// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/cartridge/game_boy_advance/gba_cartridge.h"

namespace vitrine::devices {

bool is_gba_cartridge(std::span<const std::uint8_t> start) {
  constexpr std::uint8_t kArmJump = 0xEA; // the top byte of the first instruction
  constexpr std::size_t kTitle = 0xA0;
  constexpr std::size_t kFixed = 0xB2;
  constexpr std::size_t kSum = 0xBD;
  if (start.size() < kGbaHeaderSize || start[3] != kArmJump || start[kFixed] != 0x96) {
    return false;
  }
  unsigned sum = 0x19;
  for (std::size_t at = kTitle; at <= kSum; ++at) {
    sum += start[at];
  }
  return (sum & 0xFF) == 0;
}

} // namespace vitrine::devices
