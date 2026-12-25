// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/calendar.h"

#include <algorithm>
#include <charconv>
#include <cstddef>

namespace vitrine::cores {
namespace {

int days_in(int month, int year) {
  constexpr int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  return kDays[std::clamp(month, 1, 12) - 1] + (month == 2 && year % 4 == 0 ? 1 : 0);
}

// 0 for Sunday (Sakamoto's method)
int weekday_of(int year, int month, int day) {
  constexpr int kMonths[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  const int from = month < 3 ? year - 1 : year;
  return (from + from / 4 - from / 100 + from / 400 + kMonths[month - 1] + day) % 7;
}

} // namespace

std::optional<Calendar> Calendar::from_text(std::string_view text) {
  constexpr std::size_t kLength = 19;
  if (text.size() != kLength) {
    return std::nullopt;
  }
  const auto number = [&](std::size_t at, std::size_t digits) {
    int value = -1;
    const char* end = text.data() + at + digits;
    return std::from_chars(text.data() + at, end, value).ptr == end ? value : -1;
  };
  const int year = number(0, 4);
  const int month = number(5, 2);
  const int day = number(8, 2);
  const int hour = number(11, 2);
  const int minute = number(14, 2);
  const int second = number(17, 2);
  if (year < 1980 || year >= 2080 || month < 1 || month > 12 || day < 1 || day > days_in(month, year) || hour < 0 ||
      hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 59) {
    return std::nullopt;
  }
  Calendar calendar;
  calendar.year = static_cast<std::uint16_t>(year);
  calendar.month = static_cast<std::uint8_t>(month);
  calendar.day = static_cast<std::uint8_t>(day);
  calendar.hour = static_cast<std::uint8_t>(hour);
  calendar.minute = static_cast<std::uint8_t>(minute);
  calendar.second = static_cast<std::uint8_t>(second);
  calendar.weekday = static_cast<std::uint8_t>(weekday_of(year, month, day));
  return calendar;
}

bool Calendar::count_second() {
  if (++second < 60) {
    return false;
  }
  second = 0;
  if (++minute < 60) {
    return true;
  }
  minute = 0;
  if (++hour < 24) {
    return true;
  }
  hour = 0;
  weekday = static_cast<std::uint8_t>((weekday + 1) % 7);
  if (++day <= days_in(month, year)) {
    return true;
  }
  day = 1;
  if (++month > 12) {
    month = 1;
    ++year;
  }
  return true;
}

void Calendar::sync_state(emu::StateArchive& archive) {
  archive.section("calendar", 1, [&] {
    archive.sync("year", year);
    archive.sync("month", month);
    archive.sync("day", day);
    archive.sync("hour", hour);
    archive.sync("minute", minute);
    archive.sync("second", second);
    archive.sync("weekday", weekday);
  });
}

} // namespace vitrine::cores
