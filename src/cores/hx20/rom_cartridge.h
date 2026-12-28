// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/devices/bus/hx20/romcart.cpp and romcart.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::hx20 {

// The HX-20's ROM cartridge, which goes in the bay instead of the microcassette drive. The machine can only read its ROM
// from the start to the end, a bit at a time: a counter gives the address and a shift register sends each byte, its high
// bit first.
class RomCartridge {
public:
  [[nodiscard]] static bool fits(std::size_t size) { return size == 0x2000 || size == 0x4000 || size == 0x8000; }

  void insert(std::span<const std::uint8_t> rom) { rom_.assign(rom.begin(), rom.end()); }
  [[nodiscard]] bool inserted() const { return !rom_.empty(); }
  void power_on();

  void set_count_clock(bool level);
  void set_shift_clock(bool level);
  void set_counter_clear(bool on);
  void set_shift_enable(bool on);
  void set_power(bool on) { power_ = on; }

  [[nodiscard]] bool output() const { return power_ && (shift_ & 0x80) != 0; }

  void sync_state(emu::StateArchive& archive);

private:
  std::vector<std::uint8_t> rom_;
  std::uint16_t counter_ = 0;
  std::uint8_t shift_ = 0;
  bool count_clock_ = false; // while it is low, the shift clock loads the register
  bool shift_clock_ = false;
  bool counter_clear_ = false;
  bool shift_enable_ = false;
  bool power_ = false;
};

} // namespace vitrine::cores::hx20
