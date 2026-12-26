// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/mm58174/mm58174.h"

#include <array>
#include <cstddef>

namespace vitrine::devices {

namespace {

constexpr int kFebruary = 2;

// The number at `at`, of `digits` digits, or -1.
int number(std::string_view text, std::size_t at, std::size_t digits) {
  int value = 0;
  for (std::size_t index = at; index < at + digits; ++index) {
    if (index >= text.size() || text[index] < '0' || text[index] > '9') {
      return -1;
    }
    value = value * 10 + (text[index] - '0');
  }
  return value;
}

} // namespace

bool Mm58174::start(std::string_view date_time) {
  constexpr std::size_t kLength = 19; // YYYY-MM-DD HH:MM:SS
  if (date_time.size() != kLength) {
    return false;
  }
  const int year = number(date_time, 0, 4);
  const int month = number(date_time, 5, 2);
  const int day = number(date_time, 8, 2);
  const int hour = number(date_time, 11, 2);
  const int minute = number(date_time, 14, 2);
  const int second = number(date_time, 17, 2);
  if (year < 0 || month < 1 || month > 12 || day < 1 || day > 31 || hour < 0 || hour > 23 || minute < 0 ||
      minute > 59 || second < 0 || second > 59) {
    return false;
  }
  years_after_leap_ = year % 4;
  month_ = month;
  day_ = day;
  hour_ = hour;
  minute_ = minute;
  second_ = second;
  tenths_ = 0;
  // Sakamoto's rule for the day of the week, Sunday 0; the chip counts from 1.
  constexpr std::array<int, 12> kOffsets = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  const int counted = month < 3 ? year - 1 : year;
  weekday_ = (counted + counted / 4 - counted / 100 + counted / 400 + kOffsets[static_cast<std::size_t>(month - 1)] +
              day) % 7 + 1;
  running_ = true;
  return true;
}

void Mm58174::run_to(std::int64_t clock) {
  while (next_tenth_ <= clock) {
    next_tenth_ += tenth_clocks_;
    if (running_) {
      count_tenth();
    }
  }
}

int Mm58174::days_in_month() const {
  constexpr std::array<int, 12> kDays = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (month_ == kFebruary && years_after_leap_ == 0) {
    return 29;
  }
  return kDays[static_cast<std::size_t>(month_ - 1)];
}

void Mm58174::count_tenth() {
  if (++tenths_ < 10) {
    return;
  }
  tenths_ = 0;
  if (++second_ < 60) {
    return;
  }
  second_ = 0;
  if (++minute_ < 60) {
    return;
  }
  minute_ = 0;
  if (++hour_ < 24) {
    return;
  }
  hour_ = 0;
  weekday_ = weekday_ % 7 + 1;
  if (++day_ <= days_in_month()) {
    return;
  }
  day_ = 1;
  if (++month_ <= 12) {
    return;
  }
  month_ = 1;
  years_after_leap_ = (years_after_leap_ + 1) % 4;
}

std::uint8_t Mm58174::read(int address) const {
  switch (address & 15) {
  case kTenths:
    return static_cast<std::uint8_t>(tenths_);
  case kSeconds:
    return static_cast<std::uint8_t>(second_ % 10);
  case kTenSeconds:
    return static_cast<std::uint8_t>(second_ / 10);
  case kMinutes:
    return static_cast<std::uint8_t>(minute_ % 10);
  case kTenMinutes:
    return static_cast<std::uint8_t>(minute_ / 10);
  case kHours:
    return static_cast<std::uint8_t>(hour_ % 10);
  case kTenHours:
    return static_cast<std::uint8_t>(hour_ / 10);
  case kDays:
    return static_cast<std::uint8_t>(day_ % 10);
  case kTenDays:
    return static_cast<std::uint8_t>(day_ / 10);
  case kWeekday:
    return static_cast<std::uint8_t>(weekday_);
  case kMonths:
    return static_cast<std::uint8_t>(month_ % 10);
  case kTenMonths:
    return static_cast<std::uint8_t>(month_ / 10);
  case kInterrupt:
    return 0; // no interrupt has been asked for
  default:
    return 0x0F; // the registers that are only written
  }
}

void Mm58174::write(int address, std::uint8_t value) {
  const int digit = value & 15;
  switch (address & 15) {
  case kMinutes:
    minute_ = minute_ / 10 * 10 + digit % 10;
    break;
  case kTenMinutes:
    minute_ = digit % 6 * 10 + minute_ % 10;
    break;
  case kHours:
    hour_ = (hour_ / 10 * 10 + digit % 10) % 24;
    break;
  case kTenHours:
    hour_ = (digit % 3 * 10 + hour_ % 10) % 24;
    break;
  case kDays:
    day_ = day_ / 10 * 10 + digit % 10;
    break;
  case kTenDays:
    day_ = digit % 4 * 10 + day_ % 10;
    break;
  case kWeekday:
    weekday_ = digit >= 1 && digit <= 7 ? digit : 1;
    break;
  case kMonths:
    month_ = month_ / 10 * 10 + digit % 10;
    break;
  case kTenMonths:
    month_ = digit % 2 * 10 + month_ % 10;
    break;
  case kLeapYear:
    // one bit says how long ago the leap year was
    years_after_leap_ = (digit & 8) != 0 ? 0 : (digit & 4) != 0 ? 1 : (digit & 2) != 0 ? 2 : 3;
    break;
  case kStartStop:
    running_ = (digit & 1) != 0;
    if (running_) {
      tenths_ = 0;
      second_ = 0; // it starts at a whole minute's first second
    }
    break;
  default: // the seconds are only read; the test and interrupt registers do nothing here
    break;
  }
  // a date that was only half written must not stop the calendar
  if (month_ < 1 || month_ > 12) {
    month_ = 1;
  }
  if (day_ < 1) {
    day_ = 1;
  }
}

void Mm58174::sync_state(emu::StateArchive& archive) {
  archive.section("mm58174", 1, [&] {
    archive.sync("next_tenth", next_tenth_);
    archive.sync("running", running_);
    archive.sync("tenths", tenths_);
    archive.sync("second", second_);
    archive.sync("minute", minute_);
    archive.sync("hour", hour_);
    archive.sync("day", day_);
    archive.sync("month", month_);
    archive.sync("weekday", weekday_);
    archive.sync("years_after_leap", years_after_leap_);
  });
}

} // namespace vitrine::devices
