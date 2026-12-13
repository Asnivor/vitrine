// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/rtc/rp5c01/rp5c01.h"

#include <chrono>
#include <span>

namespace vitrine::devices {

void Rp5c01::put_number(int index, int value) {
  digits_[static_cast<std::size_t>(index)] = static_cast<std::uint8_t>(value % 10);
  digits_[static_cast<std::size_t>(index + 1)] = static_cast<std::uint8_t>(value / 10);
}

int Rp5c01::number(int index) const {
  return digits_[static_cast<std::size_t>(index)] + 10 * digits_[static_cast<std::size_t>(index + 1)];
}

bool Rp5c01::count_up(int index, int limit) {
  const int value = number(index) + 1;
  put_number(index, value >= limit ? 0 : value);
  return value >= limit;
}

void Rp5c01::tick_second() {
  if (!count_up(kSeconds, 60) || !count_up(kMinutes, 60) || !count_up(kHours, 24)) {
    return;
  }
  // a new day
  digits_[kWeekday] = static_cast<std::uint8_t>((digits_[kWeekday] + 1) % 7);
  constexpr int kMonthLengths[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  int month = number(kMonth);
  if (month < 1 || month > 12) {
    month = 1;
  }
  const bool leap = month == 2 && digits_[kLeapYear] == 0;
  if (number(kDay) < kMonthLengths[month - 1] + (leap ? 1 : 0)) {
    put_number(kDay, number(kDay) + 1);
    return;
  }
  put_number(kDay, 1);
  if (month < 12) {
    put_number(kMonth, month + 1);
    return;
  }
  // a new year
  put_number(kMonth, 1);
  count_up(kYear, 100);
  digits_[kLeapYear] = static_cast<std::uint8_t>((digits_[kLeapYear] + 1) % 4);
}

bool Rp5c01::start(std::string_view date_time) {
  // "YYYY-MM-DD HH:MM:SS"
  if (date_time.size() != 19 || date_time[4] != '-' || date_time[7] != '-' || date_time[10] != ' ' ||
      date_time[13] != ':' || date_time[16] != ':') {
    return false;
  }
  for (std::size_t i = 0; i < date_time.size(); ++i) {
    const bool separator = i == 4 || i == 7 || i == 10 || i == 13 || i == 16;
    if (!separator && (date_time[i] < '0' || date_time[i] > '9')) {
      return false;
    }
  }
  auto two_digits = [&](std::size_t at) { return 10 * (date_time[at] - '0') + (date_time[at + 1] - '0'); };
  const int year = two_digits(0) * 100 + two_digits(2);
  const int month = two_digits(5);
  const int day = two_digits(8);
  const int hours = two_digits(11);
  const int minutes = two_digits(14);
  const int seconds = two_digits(17);
  const std::chrono::year_month_day date{std::chrono::year{year}, std::chrono::month{static_cast<unsigned>(month)},
                                         std::chrono::day{static_cast<unsigned>(day)}};
  if (!date.ok() || year < 1980 || year > 2079 || hours > 23 || minutes > 59 || seconds > 59) {
    return false;
  }
  put_number(kYear, year - 1980);
  put_number(kMonth, month);
  put_number(kDay, day);
  digits_[kWeekday] = static_cast<std::uint8_t>(std::chrono::weekday(std::chrono::sys_days(date)).c_encoding());
  put_number(kHours, hours);
  put_number(kMinutes, minutes);
  put_number(kSeconds, seconds);
  digits_[kHourMode] = 1; // 24 hours
  digits_[kLeapYear] = static_cast<std::uint8_t>(year % 4);
  cycles_ = 0;
  return true;
}

void Rp5c01::advance(std::int64_t cycles, int cycles_per_second) {
  if (cycles_per_second <= 0 || cycles <= 0 || (mode_ & 0x08) == 0) { // (the timer stopped)
    return;
  }
  cycles_ += cycles;
  while (cycles_ >= cycles_per_second) {
    cycles_ -= cycles_per_second;
    tick_second();
  }
}

std::uint8_t Rp5c01::read() const {
  if (selected_ >= 13) {
    return selected_ == 13 ? mode_ : 0; // (14 and 15 are write-only)
  }
  const auto& block = (mode_ & 0x02) != 0 ? ram_ : digits_;
  return block[static_cast<std::size_t>((mode_ & 0x01) * 13 + selected_)];
}

void Rp5c01::write(std::uint8_t value) {
  value &= 15;
  if (selected_ == 13) {
    mode_ = value;
  } else if (selected_ == 15 && (value & 0x02) != 0) {
    cycles_ = 0; // the reset register's second bit: the divider restarts (the next second a whole one away)
  } else if (selected_ < 13) {
    auto& block = (mode_ & 0x02) != 0 ? ram_ : digits_;
    block[static_cast<std::size_t>((mode_ & 0x01) * 13 + selected_)] = value;
  }
}

void Rp5c01::sync_state(emu::StateArchive& ar) {
  ar.section("rp5c01", 1, [&] {
    ar.sync("selected", selected_);
    ar.sync("mode", mode_);
    ar.sync("cycles", cycles_);
    ar.sync_array("digits", std::span(digits_));
    ar.sync_array("ram", std::span(ram_));
  });
}

} // namespace vitrine::devices
