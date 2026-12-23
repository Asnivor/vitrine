// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) R. Belmont
// Derived from: MAME src/devices/machine/mm58167.cpp and .h (BSD-3-Clause)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/rtc/mm58167/mm58167.h"

#include <optional>
#include <span>

namespace vitrine::devices {
namespace {

enum Counter : std::size_t { kThousandths, kHundredths, kSeconds, kMinutes, kHours, kWeekday, kDay, kMonth };

// The registers above the counters and the memory.
constexpr int kLatches = 0x08;
constexpr int kStatus = 0x10;
constexpr int kEnable = 0x11;
constexpr int kResetCounters = 0x12;
constexpr int kResetLatches = 0x13;
constexpr int kGo = 0x15;

// What asks for an interrupt: the bits of the status and of the register that enables them.
constexpr int kCompared = 0;
constexpr int kTenth = 1;
constexpr int kEverySecond = 2;
constexpr int kEveryMinute = 3;
constexpr int kEveryHour = 4;
constexpr int kEveryDay = 5;
constexpr int kEveryWeek = 6;
constexpr int kEveryMonth = 7;

constexpr std::array<int, 12> kMonthDays = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

constexpr std::uint8_t to_bcd(int value) { return static_cast<std::uint8_t>((value / 10 % 10) << 4 | value % 10); }
constexpr int from_bcd(std::uint8_t value) { return (value >> 4) * 10 + (value & 0x0F); }

std::optional<int> number(std::string_view text, std::size_t at, std::size_t length, int least, int most) {
  int value = 0;
  for (std::size_t index = at; index < at + length; ++index) {
    if (text[index] < '0' || text[index] > '9') {
      return std::nullopt;
    }
    value = value * 10 + (text[index] - '0');
  }
  return value >= least && value <= most ? std::optional(value) : std::nullopt;
}

// 1 for a Sunday (Tomohiko Sakamoto's method).
int day_of_week(int year, int month, int day) {
  constexpr std::array<int, 12> kOffsets = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  const int y = month < 3 ? year - 1 : year;
  return (y + y / 4 - y / 100 + y / 400 + kOffsets[static_cast<std::size_t>(month - 1)] + day) % 7 + 1;
}

} // namespace

bool Mm58167::start(std::string_view text) {
  constexpr std::string_view kForm = "0000-00-00 00:00:00";
  if (text.size() != kForm.size()) {
    return false;
  }
  for (std::size_t index = 0; index < kForm.size(); ++index) {
    if (kForm[index] != '0' && text[index] != kForm[index]) {
      return false;
    }
  }
  const auto year = number(text, 0, 4, 1, 9999);
  const auto month = number(text, 5, 2, 1, 12);
  const auto day = number(text, 8, 2, 1, 31);
  const auto hour = number(text, 11, 2, 0, 23);
  const auto minute = number(text, 14, 2, 0, 59);
  const auto seconds = number(text, 17, 2, 0, 59);
  if (!year || !month || !day || !hour || !minute || !seconds) {
    return false;
  }
  month_ = *month;
  day_ = *day;
  weekday_ = day_of_week(*year, *month, *day);
  hour_ = *hour;
  minute_ = *minute;
  second_ = *seconds;
  thousandths_ = 0;
  cycles_ = 0;
  milliseconds_ = 0;
  latches_.fill(0);
  status_ = 0;
  enabled_ = 0;
  equal_ = false;
  return true;
}

void Mm58167::advance(int cycles) {
  cycles_ += cycles;
  while (static_cast<double>(cycles_) >= static_cast<double>(milliseconds_ + 1) * cycles_per_millisecond_) {
    ++milliseconds_;
    millisecond();
  }
}

void Mm58167::millisecond() {
  if (++thousandths_ == 1000) {
    thousandths_ = 0;
    second();
  }
  if (thousandths_ % 100 == 0) {
    request(kTenth);
  }
  compare();
}

void Mm58167::second() {
  request(kEverySecond);
  if (++second_ < 60) {
    return;
  }
  second_ = 0;
  request(kEveryMinute);
  if (++minute_ < 60) {
    return;
  }
  minute_ = 0;
  request(kEveryHour);
  if (++hour_ < 24) {
    return;
  }
  hour_ = 0;
  request(kEveryDay);
  if (++weekday_ > 7) {
    weekday_ = 1;
    request(kEveryWeek);
  }
  // It knows no leap years.
  if (++day_ <= kMonthDays[static_cast<std::size_t>(month_ - 1)]) {
    return;
  }
  day_ = 1;
  month_ = month_ % 12 + 1;
  request(kEveryMonth);
}

// The memory equals the counters, where a digit with its two top bits set equals every one. The thousandths have only
// the high digit, and the day of the week only the low one.
void Mm58167::compare() {
  bool equal = true;
  for (std::size_t index = 0; index < kCounters && equal; ++index) {
    const std::uint8_t wanted = latches_[index];
    const std::uint8_t now = counter(index);
    const bool low = index == kThousandths || (wanted & 0x0C) == 0x0C || (wanted & 0x0F) == (now & 0x0F);
    const bool high = index == kWeekday || (wanted & 0xC0) == 0xC0 || (wanted & 0xF0) == (now & 0xF0);
    equal = low && high;
  }
  if (equal && !equal_) {
    request(kCompared);
  }
  equal_ = equal;
}

void Mm58167::request(int source) {
  const auto bit = static_cast<std::uint8_t>(1 << source);
  if ((enabled_ & bit) != 0) {
    status_ |= bit;
  }
}

std::uint8_t Mm58167::counter(std::size_t index) const {
  switch (index) {
  case kThousandths:
    return static_cast<std::uint8_t>(thousandths_ % 10 << 4);
  case kHundredths:
    return to_bcd(thousandths_ / 10);
  case kSeconds:
    return to_bcd(second_);
  case kMinutes:
    return to_bcd(minute_);
  case kHours:
    return to_bcd(hour_);
  case kWeekday:
    return to_bcd(weekday_);
  case kDay:
    return to_bcd(day_);
  default:
    return to_bcd(month_);
  }
}

std::uint8_t Mm58167::peek(int reg) const {
  reg &= 0x1F;
  if (reg < kLatches) {
    return counter(static_cast<std::size_t>(reg));
  }
  if (reg < kStatus) {
    return latches_[static_cast<std::size_t>(reg - kLatches)];
  }
  // The status bit at 14h, which tells that a counter changed while it was read, is always 0: none does here.
  return reg == kStatus ? status_ : reg == kEnable ? enabled_ : std::uint8_t{0};
}

std::uint8_t Mm58167::read(int reg) {
  const std::uint8_t value = peek(reg);
  if ((reg & 0x1F) == kStatus) {
    status_ = 0;
  }
  return value;
}

void Mm58167::write(int reg, std::uint8_t value) {
  reg &= 0x1F;
  if (reg >= kLatches && reg < kStatus) {
    latches_[static_cast<std::size_t>(reg - kLatches)] = value;
    return;
  }
  const int decimal = from_bcd(value);
  const auto within = [&](int least, int most) { return decimal < least ? least : decimal > most ? most : decimal; };
  switch (reg) {
  case kThousandths:
    thousandths_ = thousandths_ / 10 * 10 + (value >> 4) % 10;
    break;
  case kHundredths:
    thousandths_ = within(0, 99) * 10 + thousandths_ % 10;
    break;
  case kSeconds:
    second_ = within(0, 59);
    break;
  case kMinutes:
    minute_ = within(0, 59);
    break;
  case kHours:
    hour_ = within(0, 23);
    break;
  case kWeekday:
    weekday_ = within(1, 7);
    break;
  case kDay:
    day_ = within(1, 31);
    break;
  case kMonth:
    month_ = within(1, 12);
    break;
  case kEnable:
    enabled_ = value;
    break;
  case kResetCounters:
    if (value == 0xFF) {
      thousandths_ = second_ = minute_ = hour_ = 0;
      weekday_ = day_ = month_ = 1;
    }
    break;
  case kResetLatches:
    if (value == 0xFF) {
      latches_.fill(0);
    }
    break;
  case kGo:
    thousandths_ = 0;
    break;
  default:
    break;
  }
}

void Mm58167::sync_state(emu::StateArchive& archive) {
  archive.section("Mm58167", 1, [&] {
    archive.sync("cycles", cycles_);
    archive.sync("milliseconds", milliseconds_);
    archive.sync("thousandths", thousandths_);
    archive.sync("second", second_);
    archive.sync("minute", minute_);
    archive.sync("hour", hour_);
    archive.sync("weekday", weekday_);
    archive.sync("day", day_);
    archive.sync("month", month_);
    archive.sync_array("latches", std::span(latches_));
    archive.sync("status", status_);
    archive.sync("enabled", enabled_);
    archive.sync("equal", equal_);
    if (archive.is_reading() && (month_ < 1 || month_ > 12 || cycles_ < 0 || milliseconds_ < 0)) {
      throw emu::StateError("The MM58167's state is out of range");
    }
  });
}

} // namespace vitrine::devices
