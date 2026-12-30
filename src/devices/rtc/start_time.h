// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <chrono>
#include <cstddef>
#include <optional>
#include <string_view>

namespace vitrine::devices {

// The date and time that a clock is set to when the power comes on, from a setting.
struct StartTime {
  int year, month, day;
  int weekday; // 0: Sunday
  int hour, minute, second;
};

// "1984-01-24 10:00:00", or nothing if it isn't a date and time in that form.
inline std::optional<StartTime> parse_start_time(std::string_view text) {
  constexpr std::string_view kShape = "0000-00-00 00:00:00";
  if (text.size() != kShape.size()) {
    return std::nullopt;
  }
  for (std::size_t i = 0; i < kShape.size(); ++i) {
    const bool digit = text[i] >= '0' && text[i] <= '9';
    if (kShape[i] == '0' ? !digit : text[i] != kShape[i]) {
      return std::nullopt;
    }
  }
  const auto number = [&](std::size_t at) { return 10 * (text[at] - '0') + (text[at + 1] - '0'); };
  StartTime time{number(0) * 100 + number(2), number(5), number(8), 0, number(11), number(14), number(17)};
  const std::chrono::year_month_day date{std::chrono::year{time.year},
                                         std::chrono::month{static_cast<unsigned>(time.month)},
                                         std::chrono::day{static_cast<unsigned>(time.day)}};
  if (!date.ok() || time.hour > 23 || time.minute > 59 || time.second > 59) {
    return std::nullopt;
  }
  time.weekday = static_cast<int>(std::chrono::weekday(std::chrono::sys_days(date)).c_encoding());
  return time;
}

} // namespace vitrine::devices
