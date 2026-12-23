// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

namespace vitrine::devices {

// The PC-80/88 connects three command lines and DATA IN separately
// from STB and CLK. Only elapsed machine cycles advance the calendar.
class Upd1990a {
public:
  void advance(int cycles, int frequency);
  void pins(int data, bool strobe, bool clock);
  bool output() const { return (shift_ & 1) != 0; }
  // The five bytes of the date, for a machine that reads them through a sub-CPU: the month and weekday (a digit each),
  // the day, the hour, the minute and the second, in BCD, the month highest.
  [[nodiscard]] std::uint64_t calendar() const { return calendar_; }
  void set_calendar(std::uint64_t value) { calendar_ = value; }
  void sync_state(emu::StateArchive& archive);

  // The calendar's 40 bits, for a machine whose battery keeps them.
  [[nodiscard]] std::uint64_t calendar() const { return calendar_; }
  void set_calendar(std::uint64_t calendar) { calendar_ = calendar & 0xFFFFFFFFFF; }

private:
  std::uint64_t calendar_ = 0x1501000000;
  std::uint64_t shift_ = 0;
  int fraction_ = 0, command_ = 0;
  bool strobe_ = false, clock_ = false;
};

} // namespace vitrine::devices
