// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder,Sven Schnelle
// Derived from: MAME @ db241df3f0 src/devices/machine/msm58321.cpp and msm58321.h (the register model)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/io/msm58321/msm58321.h"

#include <algorithm>
#include <span>

namespace vitrine::devices {
namespace {

constexpr int kSecondClocks = 32768;
constexpr int kBusyBefore = 8; // 244 us (FM Towns Technical Databook, page 85: 244 + 430 us)
constexpr int kBusyAfter = 14; // 427 us
constexpr int kHour24Bit = 8;  // the tens of hours' bit 3
constexpr int kAfternoonBit = 4;

} // namespace

bool Msm58321::start(std::string_view text) {
  constexpr std::string_view kShape = "0000-00-00 00:00:00";
  if (text.size() != kShape.size()) {
    return false;
  }
  for (std::size_t i = 0; i < text.size(); ++i) {
    if (kShape[i] == '0' ? text[i] < '0' || text[i] > '9' : text[i] != kShape[i]) {
      return false;
    }
  }
  const auto two = [&](std::size_t at) { return (text[at] - '0') * 10 + text[at + 1] - '0'; };
  const int year = two(0) * 100 + two(2);
  const int month = two(5);
  const int day = two(8);
  if (month < 1 || month > 12 || day < 1 || day > 31 || two(11) > 23 || two(14) > 59 || two(17) > 59) {
    return false;
  }
  digits_[k10Hour] = kHour24Bit;
  set_pair(kYear, year % 100);
  set_pair(kMonth, month);
  set_pair(kDay, day);
  set_hour24(two(11));
  set_pair(kMinute, two(14));
  set_pair(kSecond, two(17));
  // Zeller's congruence, with 0 for Sunday.
  const int shifted_month = month < 3 ? month + 12 : month;
  const int shifted_year = month < 3 ? year - 1 : year;
  const int zeller =
      day + 13 * (shifted_month + 1) / 5 + shifted_year + shifted_year / 4 - shifted_year / 100 + shifted_year / 400;
  digits_[kWeekday] = static_cast<std::uint8_t>((zeller + 6) % 7);
  divider_ = 0;
  return true;
}

void Msm58321::run_to(std::int64_t clock) {
  while (clock_ < clock) {
    const auto step = static_cast<int>(std::min<std::int64_t>(clock - clock_, kSecondClocks - divider_));
    clock_ += step;
    divider_ += step;
    if (divider_ == kSecondClocks) {
      divider_ = 0;
      next_second();
    }
  }
}

int Msm58321::pair(int units) const {
  const int tens_mask = units == kDay ? 3 : 15; // the tens of days share their register with the leap year's choice
  const auto at = static_cast<std::size_t>(units);
  return digits_[at] + (digits_[at + 1] & tens_mask) * 10;
}

void Msm58321::set_pair(int units, int value) {
  const auto at = static_cast<std::size_t>(units);
  const int kept = units == kDay ? digits_[at + 1] & 12 : 0;
  digits_[at] = static_cast<std::uint8_t>(value % 10);
  digits_[at + 1] = static_cast<std::uint8_t>(value / 10 | kept);
}

int Msm58321::hour24() const {
  const int tens = digits_[k10Hour];
  if ((tens & kHour24Bit) != 0) {
    return digits_[kHour] + (tens & 3) * 10;
  }
  return (digits_[kHour] + (tens & 1) * 10) % 12 + ((tens & kAfternoonBit) != 0 ? 12 : 0);
}

void Msm58321::set_hour24(int hour) {
  int flags = digits_[k10Hour] & kHour24Bit;
  if (flags == 0) {
    flags = hour >= 12 ? kAfternoonBit : 0;
    hour = hour % 12 == 0 ? 12 : hour % 12;
  }
  digits_[kHour] = static_cast<std::uint8_t>(hour % 10);
  digits_[k10Hour] = static_cast<std::uint8_t>(hour / 10 | flags);
}

int Msm58321::days_in_month() const {
  const int month = pair(kMonth);
  if (month == 2) {
    // Which years are leap ones: the remainder of the year by 4 (OKI's data sheet, the D10 register).
    constexpr int kRemainder[] = {0, 3, 2, 1};
    return pair(kYear) % 4 == kRemainder[digits_[k10Day] >> 2] ? 29 : 28;
  }
  return month == 4 || month == 6 || month == 9 || month == 11 ? 30 : 31;
}

void Msm58321::next_second() {
  if (pair(kSecond) < 59) {
    set_pair(kSecond, pair(kSecond) + 1);
    return;
  }
  set_pair(kSecond, 0);
  if (pair(kMinute) < 59) {
    set_pair(kMinute, pair(kMinute) + 1);
    return;
  }
  set_pair(kMinute, 0);
  if (hour24() < 23) {
    set_hour24(hour24() + 1);
    return;
  }
  set_hour24(0);
  digits_[kWeekday] = static_cast<std::uint8_t>((digits_[kWeekday] + 1) % 7);
  if (pair(kDay) < days_in_month()) {
    set_pair(kDay, pair(kDay) + 1);
    return;
  }
  set_pair(kDay, 1);
  if (pair(kMonth) < 12) {
    set_pair(kMonth, pair(kMonth) + 1);
    return;
  }
  set_pair(kMonth, 1);
  set_pair(kYear, (pair(kYear) + 1) % 100);
}

void Msm58321::write(std::uint8_t value) {
  if (address_ < kReset) {
    digits_[address_] = value & 15;
  } else if (address_ == kReset) {
    divider_ = 0;
  }
}

std::uint8_t Msm58321::read() const {
  if (address_ < kReset) {
    return digits_[address_];
  }
  if (address_ == kReset) {
    return 0;
  }
  // The reference signals: 1024 Hz, and low for 122 us each second, minute and hour.
  const bool pulse = divider_ < 4;
  const bool minute = pulse && pair(kSecond) == 0;
  const bool hour = minute && pair(kMinute) == 0;
  return static_cast<std::uint8_t>(((divider_ / 16) & 1) | (pulse ? 0 : 2) | (minute ? 0 : 4) | (hour ? 0 : 8));
}

bool Msm58321::busy() const { return divider_ < kBusyAfter || divider_ >= kSecondClocks - kBusyBefore; }

void Msm58321::sync_state(emu::StateArchive& archive) {
  archive.section("msm58321", 1, [&] {
    archive.sync_array("digits", std::span(digits_));
    archive.sync("address", address_);
    archive.sync("divider", divider_);
    archive.sync("clock", clock_);
  });
}

} // namespace vitrine::devices
