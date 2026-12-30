// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/sfc/memory/ (Bus::mirror)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include <bit>
#include <cstddef>

namespace vitrine {

// Where an address ends up in a memory whose size isn't a power of two: each of its parts is there over and over.
[[nodiscard]] constexpr std::size_t mirrored(std::size_t address, std::size_t size) {
  if (size == 0) {
    return 0;
  }
  std::size_t base = 0;
  while (address >= size) {
    const std::size_t line = std::bit_floor(address); // the uppermost that is on
    address -= line;
    if (size > line) {
      size -= line;
      base += line;
    }
  }
  return base + address;
}

} // namespace vitrine
