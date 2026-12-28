// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ 620acad1fa ares/pce/vdp/vpc.cpp (the windows and priorities), Copyright (c) 2004-2025 ares
// team, Near et al (ISC, licenses/ares-ISC.txt)
#include "cores/pcengine/huc6202.h"

namespace vitrine::cores::pcengine {
std::uint8_t HuC6202::read(int port) const {
  int index = port & 7;
  return index < 6 ? registers_[index] : 0; // ST0/1/2 select is write only.
}

void HuC6202::write(int port, std::uint8_t value) {
  int index = port & 7;
  if (index < 7) {
    registers_[index] = (index == 3 || index == 5) ? value & 3 : value;
  }
}

void HuC6202::mix(std::span<std::uint16_t> first, std::span<const std::uint16_t> second, int divider) const {
  // ares pce/vdp/vpc.cpp measures the two ten-bit boundaries from a
  // 64-count origin at half the master rate. Windows overlap independently.
  int left = registers_[2] + 256 * registers_[3] - 64;
  int right = registers_[4] + 256 * registers_[5] - 64;
  int clock = 0;
  for (std::size_t x = 0; x < first.size(); ++x, clock += divider) {
    int pair = registers_[clock / 2 > right ? 1 : 0];
    int control = (clock / 2 > left ? pair >> 4 : pair) & 15;
    auto front = first[x];
    auto back = second[x];
    bool visible0 = (control & 1) != 0 && (front & 15) != 0;
    bool visible1 = (control & 2) != 0 && (back & 15) != 0;
    // Mode 1 raises the second sprite layer above the first background.
    // Mode 2 puts first-controller sprites behind the whole second image.
    bool sprite0 = (front & 256) != 0;
    bool sprite1 = (back & 256) != 0;
    int mode = control >> 2;
    bool prefer1 = (mode == 1 && !sprite0 && sprite1) || (mode == 2 && sprite0);
    first[x] = visible1 && (!visible0 || prefer1) ? back : visible0 ? front : 0;
  }
}
} // namespace vitrine::cores::pcengine
