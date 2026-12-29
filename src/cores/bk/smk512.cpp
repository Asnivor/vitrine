// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// Derived from: bk-catalog emulator/src/peripherals/controllers/SmkMemoryManager.js @ 4504ce81b3,
//   Copyright (c) 2026 Ivan "VDM" Kalininskiy (GPL-3.0), which follows bkemu-android's SmkMemoryManager.java
//   @ ecbba45dcb, Copyright (C) 2021 Victor Antonovich (GPL-3.0-or-later)
#include "cores/bk/smk512.h"

namespace vitrine::cores::bk {

bool Smk512::write_control(std::uint16_t value) {
  constexpr int kPatternMask = 0xF;
  constexpr int kPattern = 6;
  const bool was_armed = armed_;
  armed_ = (value & kPatternMask) == kPattern;
  if (!was_armed || armed_) {
    return false;
  }
  layout_ = value;
  return true;
}

int Smk512::page() const {
  return (layout_ >> 10 & 1) | (layout_ >> 2 & 1) << 1 | (layout_ >> 3 & 1) << 2 | (layout_ & 1) << 3;
}

int Smk512::segment(std::size_t index) const {
  constexpr int kOf10 = -4; // the monitor of a BK-0010; nothing on a BK-0011M
  constexpr int kOf11 = -5; // and the other way round
  constexpr int kOwn = kMachine;
  using Layout = std::array<int, kSegments>;
  static constexpr Layout kLayouts[] = {
      {kOf11, kOf11, kOf11, kOf11, 4, 5, 6, 7},          // 000: a BK-0011M's halt mode
      {4, 5, 6, 7, 0, 1, 2, 3},                          // 020: all of it memory, the registers' addresses too
      {kOwn, kOwn, kOwn, kOwn, 4, 5, 6, 7},              // 040: memory in place of a BK-0011M's system
      {kOf10, kOf10, 2, 3, 4, 5, kRom, 7},               // 060: a BK-0010 with memory behind its monitor
      {0, 1, 2, 3, 4, 5, 6, 7},                          // 100: a BK-0010's halt mode
      {0, 1, 2, 3, 4, 5, 6, 7},                          // 120: all of it memory
      {kOwn, kOwn, kOwn, kOwn, kOwn, kOwn, kRom, 7},     // 140: a BK-0011M as it is
      {kOf10, kOf10, 6, 7, 0, 1, kRom, kRom},            // 160: at the start
  };
  const int what = kLayouts[mode() >> 4][index];
  if (what == kOf10 || what == kOf11) {
    return bk11_ == (what == kOf11) ? kMachine : kNothing;
  }
  return what >= 0 ? page() * static_cast<int>(kSegments) + what : what;
}

bool Smk512::reads_registers(std::uint16_t address) const {
  if (address < kRegisters) {
    return false;
  }
  if (mode() != kStart && mode() != kAllRam) {
    return true;
  }
  switch (address & 0xFFFE) {
  case 0177130:
  case 0177132:
  case 0177660:
  case 0177662:
  case 0177664:
  case 0177714:
    return true;
  case 0177716: // the processor finds its start address in the ROM
    return mode() != kStart;
  default:
    return address >= 0177740 && address < 0177760; // the hard disk
  }
}

void Smk512::sync_state(emu::StateArchive& archive) {
  archive.sync("smk_layout", layout_);
  archive.sync("smk_armed", armed_);
}

} // namespace vitrine::cores::bk
