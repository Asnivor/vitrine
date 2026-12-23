// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>

namespace vitrine::cores::ibmpc {

// The master clock: ticks in which a PC's usual crystals come out as whole numbers. 14.31818 MHz, the first PC's only
// one, is 1760 of them; it gives the 4.77 MHz processor (a third), the timer (a twelfth) and the CGA's dots.
inline constexpr std::int64_t kTicksPerSecond = 25'200'000'000;
inline constexpr std::int64_t kDotTicks = 1760;                  // 14.31818 MHz
inline constexpr std::int64_t kProcessor477 = 3 * kDotTicks;     // a processor at 4.77 MHz
inline constexpr std::int64_t kProcessor716 = 2 * kDotTicks;     // and at 7.16 MHz
inline constexpr std::int64_t kTimerTicks = 12 * kDotTicks;      // 1.193182 MHz
inline constexpr std::int64_t kM24TimerTicks = 20508;            // the Olivetti M24's, 1.2288 MHz, to 0.001%
inline constexpr std::int64_t kTimerOutputDelay = 6 * kDotTicks; // the 8253's data sheet: 400 ns at most
inline constexpr std::int64_t kMonochromeDotTicks = 1550;        // 16.257 MHz, to 0.01%
inline constexpr std::int64_t kM24DotTicks = 1050;               // 24 MHz
inline constexpr std::int64_t kProcessor8 = 3150;                // 8 MHz
inline constexpr std::int64_t kProcessor4 = 2 * kProcessor8;     // and half that
inline constexpr std::int64_t kMicrosecond = kTicksPerSecond / 1'000'000;
inline constexpr std::int64_t kNever = INT64_MAX;

} // namespace vitrine::cores::ibmpc
