// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>

namespace vitrine::devices {

// A Z80's registers as a snapshot holds them.
struct Z80Registers {
  std::uint16_t af = 0, bc = 0, de = 0, hl = 0, ix = 0, iy = 0, pc = 0, sp = 0;
  std::uint16_t af2 = 0, bc2 = 0, de2 = 0, hl2 = 0; // the other set
  std::uint8_t i = 0, r = 0;
  bool iff1 = false, iff2 = false;
  int im = 0;
};

} // namespace vitrine::devices
