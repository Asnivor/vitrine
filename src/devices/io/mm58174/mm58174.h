// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <string_view>

namespace vitrine::devices {

// National Semiconductor's MM58174A real-time clock (the Corvus Concept): sixteen 4-bit registers, from tenths of a
// second to months, with the day of the week and a count of the years since a leap year, which is all that it knows of
// the year. Written from the data sheet. Time is the machine's clock, never the host's: start() sets the date, and
// run_to() counts on from it.
class Mm58174 {
public:
  // The registers, by their addresses.
  enum Register {
    kTest = 0,     // write only
    kTenths,       // read only
    kSeconds,      // read only, as are the tens
    kTenSeconds,
    kMinutes,
    kTenMinutes,
    kHours,
    kTenHours,
    kDays,
    kTenDays,
    kWeekday,      // 1 to 7
    kMonths,
    kTenMonths,
    kLeapYear,     // write only: 8 a leap year, 4, 2 and 1 the years after one
    kStartStop,    // write only: bit 0 starts the clock, at a whole second
    kInterrupt,
  };

  explicit Mm58174(std::int64_t clock_hz) : tenth_clocks_(clock_hz / 10), next_tenth_(clock_hz / 10) {}

  // "YYYY-MM-DD HH:MM:SS". False, and the clock unchanged, if it isn't one.
  bool start(std::string_view date_time);
  void run_to(std::int64_t clock);
  [[nodiscard]] std::uint8_t read(int address) const;
  void write(int address, std::uint8_t value);
  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] int days_in_month() const;
  void count_tenth();

  std::int64_t tenth_clocks_;
  std::int64_t next_tenth_;
  bool running_ = true;
  int tenths_ = 0;
  int second_ = 0;
  int minute_ = 0;
  int hour_ = 0;
  int day_ = 1;
  int month_ = 1;
  int weekday_ = 1;
  int years_after_leap_ = 0; // 0 in a leap year
};

} // namespace vitrine::devices
