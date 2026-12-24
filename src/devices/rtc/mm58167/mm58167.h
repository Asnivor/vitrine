// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <string_view>

namespace vitrine::devices {

// National Semiconductor's MM58167A real-time clock (the Kaypro 2X's and 10's): 32 registers, in BCD.
//
//   00-07 the time: thousandths (high digit), hundredths and tenths, seconds, minutes, hours, day of the week (1-7),
//         day of the month, month. It has no year, and February always has 28 days.
//   08-0F eight bytes of RAM in the same shape, which the clock compares with the time
//   10 what has interrupted (cleared by reading)    11 what may interrupt
//   12 resets the counters whose bits are written   13 resets the RAM bytes
//   14 bit 0: the time changed while it was read    15 "go": resets the seconds and all below
//
// It runs on the machine's time, from a fixed moment.
class Mm58167 {
public:
  static constexpr int kRegisters = 32;

  void set_time(int month, int day, int day_of_week, int hour, int minute, int second);
  // From "YYYY-MM-DD HH:MM:SS"; false, and no change, if that isn't a date. The year only gives the day of the week.
  bool start(std::string_view date_time);
  void advance(std::int64_t microseconds);

  std::uint8_t read(int address);
  void write(int address, std::uint8_t value);
  [[nodiscard]] std::uint8_t peek(int address) const;
  [[nodiscard]] bool interrupt() const { return status_ != 0; }

  void sync_state(emu::StateArchive& archive);

private:
  void count_millisecond();
  [[nodiscard]] bool compares() const;

  // milliseconds, hundredths (two digits), seconds, minutes, hours, day of the week, day, month
  std::array<int, 8> counters_{0, 0, 0, 0, 0, 1, 1, 1};
  std::array<std::uint8_t, 8> latches_{};
  std::int64_t fraction_ = 0; // microseconds
  std::uint8_t status_ = 0;
  std::uint8_t control_ = 0;
  bool rolled_over_ = false;
  bool matched_ = false;
};

} // namespace vitrine::devices
