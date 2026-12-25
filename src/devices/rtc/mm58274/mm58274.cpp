// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/rtc/mm58274/mm58274.h"

#include <array>

namespace vitrine::devices {
namespace {

enum Register {
  kControl = 0,
  kTenths = 1,
  kSeconds = 2,
  kTensOfSeconds = 3,
  kMinutes = 4,
  kTensOfMinutes = 5,
  kHours = 6,
  kTensOfHours = 7,
  kDays = 8,
  kTensOfDays = 9,
  kMonths = 10,
  kTensOfMonths = 11,
  kYears = 12,
  kTensOfYears = 13,
  kWeekday = 14,
  kSetting = 15
};

// The control register, as written.
constexpr int kInterruptStopped = 0x01;
constexpr int kInterruptRegister = 0x02; // register 15 is the interrupt's, not the clock setting
constexpr int kClockStopped = 0x04;
// And as read.
constexpr int kInterruptFlag = 0x01;
constexpr int kChangedFlag = 0x08;

constexpr int kTwentyFour = 0x01;
constexpr int kAfternoon = 0x02;
constexpr int kLeapShift = 2;

constexpr int kRepeating = 0x08;
constexpr std::array<int, 8> kPeriods{0, 1, 5, 10, 50, 100, 300, 600}; // tenths of a second

constexpr int kNoon = 12;
constexpr int kFebruary = 2;

void set_units(int& value, int digit) { value = value / 10 * 10 + digit; }
void set_tens(int& value, int digit) { value = digit * 10 + value % 10; }

} // namespace

void Mm58274::set_time(int year, int month, int day, int weekday, int hour, int minute) {
  year_ = year % 100;
  since_leap_ = year % 4;
  month_ = month;
  day_ = day;
  weekday_ = weekday;
  hour_ = hour;
  minute_ = minute;
  second_ = 0;
  tenths_ = 0;
  twenty_four_ = true;
  afternoon_ = false;
}

void Mm58274::run_to(std::int64_t time) {
  if ((control_ & kClockStopped) != 0) {
    time_ = time;
    return;
  }
  while (time_ + tick_ <= time) {
    time_ += tick_;
    changed_ = true;
    count_interrupt();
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

void Mm58274::count_interrupt() {
  if ((control_ & kInterruptStopped) != 0 || interrupt_tenths_ == 0 || --interrupt_tenths_ > 0) {
    return;
  }
  interrupt_ = true;
  if ((interrupt_control_ & kRepeating) != 0) {
    interrupt_tenths_ = kPeriods[interrupt_control_ & 7];
  }
}

void Mm58274::next_minute() {
  if (++minute_ < 60) {
    return;
  }
  minute_ = 0;
  next_hour();
}

void Mm58274::next_hour() {
  if (twenty_four_) {
    if (++hour_ >= 2 * kNoon) {
      hour_ = 0;
      next_day();
    }
    return;
  }
  if (++hour_ == kNoon) {
    afternoon_ = !afternoon_;
    if (!afternoon_) {
      next_day();
    }
  } else if (hour_ > kNoon) {
    hour_ = 1;
  }
}

void Mm58274::next_day() {
  constexpr std::array<int, 12> kDaysIn{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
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
  year_ = (year_ + 1) % 100;
  since_leap_ = (since_leap_ + 1) % 4;
}

std::uint8_t Mm58274::peek(int index) const {
  int value = 0;
  switch (index & 15) {
  case kControl:
    value = (changed_ ? kChangedFlag : 0) | (interrupt_ ? kInterruptFlag : 0);
    break;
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
  case kMonths:
    value = month_ % 10;
    break;
  case kTensOfMonths:
    value = month_ / 10;
    break;
  case kYears:
    value = year_ % 10;
    break;
  case kTensOfYears:
    value = year_ / 10;
    break;
  case kWeekday:
    value = weekday_;
    break;
  case kSetting:
    if ((control_ & kInterruptRegister) != 0) {
      value = interrupt_control_;
    } else {
      value = since_leap_ << kLeapShift | (afternoon_ ? kAfternoon : 0) | (twenty_four_ ? kTwentyFour : 0);
    }
    break;
  default:
    break;
  }
  return static_cast<std::uint8_t>(value & 15);
}

std::uint8_t Mm58274::read(int index) {
  const std::uint8_t value = peek(index);
  if ((index & 15) == kControl) {
    changed_ = false;
    interrupt_ = false;
  }
  return value;
}

void Mm58274::write(int index, std::uint8_t value) {
  const int digit = value & 15;
  switch (index & 15) {
  case kControl:
    if ((digit & kClockStopped) != 0) {
      tenths_ = 0;
    }
    if ((digit & kInterruptStopped) != 0) {
      interrupt_ = false;
    } else if ((control_ & kInterruptStopped) != 0) {
      interrupt_tenths_ = kPeriods[interrupt_control_ & 7];
    }
    control_ = static_cast<std::uint8_t>(digit);
    break;
  case kSeconds:
    set_units(second_, digit);
    break;
  case kTensOfSeconds:
    set_tens(second_, digit & 7);
    break;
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
  case kMonths:
    set_units(month_, digit);
    break;
  case kTensOfMonths:
    set_tens(month_, digit & 1);
    break;
  case kYears:
    set_units(year_, digit);
    break;
  case kTensOfYears:
    set_tens(year_, digit);
    break;
  case kWeekday:
    weekday_ = digit & 7;
    break;
  case kSetting:
    if ((control_ & kInterruptRegister) != 0) {
      interrupt_control_ = static_cast<std::uint8_t>(digit);
      interrupt_tenths_ = kPeriods[digit & 7];
    } else {
      since_leap_ = digit >> kLeapShift;
      twenty_four_ = (digit & kTwentyFour) != 0;
      afternoon_ = !twenty_four_ && (digit & kAfternoon) != 0;
    }
    break;
  default:
    break; // the tenths can only be read
  }
}

void Mm58274::sync_state(emu::StateArchive& archive, const std::string& name) {
  archive.section(name, 1, [&] {
    archive.sync("time", time_);
    archive.sync("control", control_);
    archive.sync("tenths", tenths_);
    archive.sync("second", second_);
    archive.sync("minute", minute_);
    archive.sync("hour", hour_);
    archive.sync("afternoon", afternoon_);
    archive.sync("day", day_);
    archive.sync("month", month_);
    archive.sync("year", year_);
    archive.sync("weekday", weekday_);
    archive.sync("since_leap", since_leap_);
    archive.sync("twenty_four", twenty_four_);
    archive.sync("interrupt_control", interrupt_control_);
    archive.sync("interrupt_tenths", interrupt_tenths_);
    archive.sync("changed", changed_);
    archive.sync("interrupt", interrupt_);
  });
}

} // namespace vitrine::devices
