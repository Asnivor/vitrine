// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Raphael Nabet, Sergey Svishchev
// Derived from: MAME @ db241df3f0
//               src/devices/machine/mm58174.cpp (github.com/mamedev/mame): the registers, what stopping the clock
//   clears and the leap year register
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/rtc/mm58174/mm58174.h"

#include <array>

namespace vitrine::devices {
namespace {

enum Register {
  kTenths = 1,
  kSeconds = 2,
  kTensOfSeconds = 3,
  kMinutes = 4,
  kTensOfMinutes = 5,
  kHours = 6,
  kTensOfHours = 7,
  kDays = 8,
  kTensOfDays = 9,
  kWeekday = 10,
  kMonths = 11,
  kTensOfMonths = 12,
  kLeapYear = 13,
  kStart = 14,
  kInterrupts = 15
};

constexpr int kFebruary = 2;

void set_units(int& value, int digit) { value = value / 10 * 10 + digit; }
void set_tens(int& value, int digit) { value = digit * 10 + value % 10; }

} // namespace

void Mm58174::set_time(int year, int month, int day, int weekday, int hour, int minute) {
  since_leap_ = year % 4;
  month_ = month;
  day_ = day;
  weekday_ = weekday;
  hour_ = hour;
  minute_ = minute;
  second_ = 0;
  tenths_ = 0;
}

void Mm58174::run_to(std::int64_t time) {
  if (!running_) {
    time_ = time;
    return;
  }
  while (time_ + tick_ <= time) {
    time_ += tick_;
    if (++tenths_ < 10) {
      continue;
    }
    tenths_ = 0;
    if (++second_ >= 60) {
      second_ = 0;
      next_minute();
    }
  }
}

void Mm58174::next_minute() {
  constexpr std::array<int, 12> kDaysIn{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (++minute_ < 60) {
    return;
  }
  minute_ = 0;
  if (++hour_ < 24) {
    return;
  }
  hour_ = 0;
  weekday_ = weekday_ % 7 + 1;
  const bool known = month_ >= 1 && month_ <= 12;
  const int days =
      (known ? kDaysIn[static_cast<std::size_t>(month_ - 1)] : 31) + (month_ == kFebruary && since_leap_ == 0 ? 1 : 0);
  if (++day_ <= days) {
    return;
  }
  day_ = 1;
  if (++month_ <= 12) {
    return;
  }
  month_ = 1;
  since_leap_ = (since_leap_ + 1) % 4;
}

std::uint8_t Mm58174::read(int index) const {
  int value = 0;
  switch (index & 15) {
  case kTenths:
    value = tenths_;
    break;
  case kSeconds:
    value = second_ % 10;
    break;
  case kTensOfSeconds:
    value = second_ / 10;
    break;
  case kMinutes:
    value = minute_ % 10;
    break;
  case kTensOfMinutes:
    value = minute_ / 10;
    break;
  case kHours:
    value = hour_ % 10;
    break;
  case kTensOfHours:
    value = hour_ / 10;
    break;
  case kDays:
    value = day_ % 10;
    break;
  case kTensOfDays:
    value = day_ / 10;
    break;
  case kWeekday:
    value = weekday_;
    break;
  case kMonths:
    value = month_ % 10;
    break;
  case kTensOfMonths:
    value = month_ / 10;
    break;
  case kInterrupts:
    value = interrupts_;
    break;
  default:
    break; // these can only be written
  }
  return static_cast<std::uint8_t>(value & 15);
}

void Mm58174::write(int index, std::uint8_t value) {
  const int digit = value & 15;
  switch (index & 15) {
  case kMinutes:
    set_units(minute_, digit);
    break;
  case kTensOfMinutes:
    set_tens(minute_, digit & 7);
    break;
  case kHours:
    set_units(hour_, digit);
    break;
  case kTensOfHours:
    set_tens(hour_, digit & 3);
    break;
  case kDays:
    set_units(day_, digit);
    break;
  case kTensOfDays:
    set_tens(day_, digit & 3);
    break;
  case kWeekday:
    weekday_ = digit & 7;
    break;
  case kMonths:
    set_units(month_, digit);
    break;
  case kTensOfMonths:
    set_tens(month_, digit & 1);
    break;
  case kLeapYear:
    // One bit of four: 8 in a leap year, 4 in the one before it, then 2 and 1.
    since_leap_ = (digit & 8) != 0 ? 0 : (digit & 4) != 0 ? 3 : (digit & 2) != 0 ? 2 : 1;
    break;
  case kStart:
    running_ = (digit & 1) != 0;
    if (!running_) {
      tenths_ = 0;
      second_ = 0;
    }
    break;
  case kInterrupts:
    interrupts_ = static_cast<std::uint8_t>(digit);
    break;
  default:
    break; // the test register, and the seconds, which only start and stop clear
  }
}

void Mm58174::sync_state(emu::StateArchive& archive, const std::string& name) {
  archive.section(name, 1, [&] {
    archive.sync("time", time_);
    archive.sync("running", running_);
    archive.sync("tenths", tenths_);
    archive.sync("second", second_);
    archive.sync("minute", minute_);
    archive.sync("hour", hour_);
    archive.sync("day", day_);
    archive.sync("month", month_);
    archive.sync("weekday", weekday_);
    archive.sync("since_leap", since_leap_);
    archive.sync("interrupts", interrupts_);
  });
}

} // namespace vitrine::devices
