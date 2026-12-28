// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Raphael Nabet, Sergey Svishchev
// Derived from: MAME @ db241df3f0
//               src/devices/machine/mm58174.cpp (github.com/mamedev/mame): the registers, what stopping the clock
//   clears and the leap year register
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <string>

namespace vitrine::devices {

// National Semiconductor's MM58174A real-time clock: sixteen registers of four bits (README.md). It keeps no year, only
// how long ago the last leap year was. It runs on the machine's time, so that a recording reads the same clock on every
// run.
class Mm58174 {
public:
  // `tick` is a tenth of a second in the caller's own units.
  explicit Mm58174(std::int64_t tick) : tick_(tick) {}

  // The year is there for its leap years; Sunday is day 1.
  void set_time(int year, int month, int day, int weekday, int hour, int minute);
  void run_to(std::int64_t time);

  [[nodiscard]] std::uint8_t read(int index) const;
  void write(int index, std::uint8_t value);

  void sync_state(emu::StateArchive& archive, const std::string& name);

private:
  void next_minute();

  std::int64_t tick_;
  std::int64_t time_ = 0;
  bool running_ = true;
  int tenths_ = 0;
  int second_ = 0;
  int minute_ = 0;
  int hour_ = 0;
  int day_ = 1;
  int month_ = 1;
  int weekday_ = 1;
  int since_leap_ = 0; // years
  std::uint8_t interrupts_ = 0;
};

} // namespace vitrine::devices
