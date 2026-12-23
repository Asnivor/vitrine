// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>

namespace vitrine::cores::fmtowns {

// The machine's master time: 2 GHz ticks of half a nanosecond, in which the processors' clocks (16, 20 and 33 MHz) and the
// sound chips' 8 MHz are whole numbers.
inline constexpr std::int64_t kTicksPerSecond = 2'000'000'000;
inline constexpr std::int64_t kMillisecond = kTicksPerSecond / 1'000;
inline constexpr std::int64_t kMicrosecond = kTicksPerSecond / 1'000'000;

// How many whole clocks of `rate` hertz have passed by a time, and when a clock comes. The others (the timers' 307.2 kHz,
// the calendar's crystal) don't divide the master time, so they are counted from zero each time and never drift.
[[nodiscard]] constexpr std::int64_t clocks_at(std::int64_t time, std::int64_t rate) {
  return time / kTicksPerSecond * rate + time % kTicksPerSecond * rate / kTicksPerSecond;
}
[[nodiscard]] constexpr std::int64_t time_of_clock(std::int64_t clock, std::int64_t rate) {
  return clock / rate * kTicksPerSecond + (clock % rate * kTicksPerSecond + rate - 1) / rate;
}

} // namespace vitrine::cores::fmtowns
