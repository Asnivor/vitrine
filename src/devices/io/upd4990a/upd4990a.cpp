// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Curt Coder, hap
// Derived from: MAME @ db241df3f0 src/devices/machine/upd1990a.cpp (serial protocol)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/io/upd4990a/upd4990a.h"

#include <array>
#include <cstddef>

namespace vitrine::devices {
namespace {

enum Command { kHold, kShift, kSetTime, kReadTime };
constexpr int kSerialCommand = 7;
constexpr std::uint64_t kCalendarMask = 0xFFFFFFFFFFFF;

int from_bcd(std::uint64_t value) { return static_cast<int>((value >> 4 & 15) * 10 + (value & 15)); }
std::uint64_t to_bcd(int value) { return static_cast<std::uint64_t>(value / 10 * 16 + value % 10); }

int days_in(int month, int year) {
  static constexpr std::array<int, 12> kDays{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  // The chip takes every fourth year of its two digits as a leap year.
  return month == 2 && year % 4 == 0 ? 29 : kDays[static_cast<std::size_t>((month + 11) % 12)];
}

std::uint64_t pack(int year, int month, int weekday, int day, int hour, int minute, int second) {
  return to_bcd(year) << 40 | static_cast<std::uint64_t>(month << 4 | weekday) << 32 | to_bcd(day) << 24 |
         to_bcd(hour) << 16 | to_bcd(minute) << 8 | to_bcd(second);
}

} // namespace

void Upd4990a::set(std::string_view date_time) {
  const auto number = [&](std::size_t at, std::size_t length) {
    int value = 0;
    for (std::size_t i = at; i < at + length && i < date_time.size(); ++i) {
      value = value * 10 + (date_time[i] - '0');
    }
    return value;
  };
  const int year = number(0, 4);
  const int month = number(5, 2);
  const int day = number(8, 2);
  // Zeller's congruence, turned to count from Sunday.
  const int shifted_month = month < 3 ? month + 12 : month;
  const int shifted_year = month < 3 ? year - 1 : year;
  const int weekday = (day + 13 * (shifted_month + 1) / 5 + shifted_year + shifted_year / 4 - shifted_year / 100 +
                       shifted_year / 400 + 6) %
                      7;
  calendar_ = pack(year % 100, month, weekday, day, number(11, 2), number(14, 2), number(17, 2));
  fraction_ = 0;
}

void Upd4990a::advance(std::int64_t numerator, std::int64_t denominator) {
  if (command_ == kSetTime) {
    return;
  }
  fraction_ += numerator;
  while (fraction_ >= denominator) {
    fraction_ -= denominator;
    tick();
  }
}

void Upd4990a::tick() {
  int second = from_bcd(calendar_) + 1;
  int minute = from_bcd(calendar_ >> 8);
  int hour = from_bcd(calendar_ >> 16);
  int day = from_bcd(calendar_ >> 24);
  int weekday = static_cast<int>(calendar_ >> 32 & 15);
  int month = static_cast<int>(calendar_ >> 36 & 15);
  int year = from_bcd(calendar_ >> 40);
  if (second >= 60) {
    second = 0;
    ++minute;
  }
  if (minute >= 60) {
    minute = 0;
    ++hour;
  }
  if (hour >= 24) {
    hour = 0;
    ++day;
    weekday = (weekday + 1) % 7;
  }
  if (day > days_in(month, year)) {
    day = 1;
    ++month;
  }
  if (month > 12) {
    month = 1;
    year = (year + 1) % 100;
  }
  calendar_ = pack(year, month, weekday, day, hour, minute, second);
}

void Upd4990a::pins(int command, bool data, bool strobe, bool clock) {
  const bool serial = (command & 7) == kSerialCommand;
  if (strobe && !strobe_) {
    const int given = serial ? static_cast<int>(shift_ >> 48 & 15) : command & 7;
    // The rest set the timing pulse, which the PC-98 doesn't use.
    if (given <= kReadTime) {
      command_ = given;
    }
    if (given == kReadTime) {
      shift_ = (shift_ & ~kCalendarMask) | calendar_;
    } else if (given == kSetTime) {
      calendar_ = shift_ & kCalendarMask;
      fraction_ = 0;
    }
  }
  if (clock && !clock_) {
    const std::uint64_t in = data ? 1 : 0;
    if (serial) {
      const std::uint64_t nibble = shift_ >> 48;
      std::uint64_t calendar = shift_ & kCalendarMask;
      if (command_ == kShift) {
        calendar = calendar >> 1 | (nibble & 1) << 47;
      }
      shift_ = (nibble >> 1 | in << 3) << 48 | calendar;
    } else if (command_ == kShift) {
      shift_ = (shift_ & ~kCalendarMask) | (shift_ & kCalendarMask) >> 1 | in << 47;
    }
  }
  strobe_ = strobe;
  clock_ = clock;
}

void Upd4990a::sync_state(emu::StateArchive& archive) {
  archive.section("upd4990a", 1, [&] {
    archive.sync("calendar", calendar_);
    archive.sync("shift", shift_);
    archive.sync("fraction", fraction_);
    archive.sync("command", command_);
    archive.sync("strobe", strobe_);
    archive.sync("clock", clock_);
  });
}

} // namespace vitrine::devices
