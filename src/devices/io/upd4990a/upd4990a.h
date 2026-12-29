// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Curt Coder, hap
// Derived from: MAME @ db241df3f0 src/devices/machine/upd1990a.cpp (serial protocol)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <string_view>

namespace vitrine::devices {

// NEC's uPD4990A serial calendar: the uPD1990A with a year, a leap year and commands that can come down the data line
// (NEC, uPD4990A data sheet). Only the machine's own time moves it.
class Upd4990a {
public:
  // "1990-04-01 12:30:00".
  void set(std::string_view date_time);
  // `numerator` / `denominator` seconds have passed.
  void advance(std::int64_t numerator, std::int64_t denominator);
  // The C0 to C2 pins, DATA IN, STB and CLK.
  void pins(int command, bool data, bool strobe, bool clock);
  [[nodiscard]] bool output() const { return (shift_ & 1) != 0; }
  // Seconds, minutes, hours, day, weekday and month, year: BCD from the bottom, but the month is binary.
  [[nodiscard]] std::uint64_t calendar() const { return calendar_; }

  void sync_state(emu::StateArchive& archive);

private:
  void tick();

  std::uint64_t calendar_ = 0x900000000000 | 0x1101000000; // 1 January 1990, a Monday
  std::uint64_t shift_ = 0;                                // 48 bits of calendar and four of command
  std::int64_t fraction_ = 0;
  int command_ = 0;
  bool strobe_ = false;
  bool clock_ = false;
};

} // namespace vitrine::devices
