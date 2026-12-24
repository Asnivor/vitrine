// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>

namespace vitrine::cores::riscpc {

// The machine's time. Every clock on the board but the video's is a whole number of these: the 64 MHz one that times
// the memory, and the processors' 30, 32, 40 and 48 MHz.
inline constexpr std::int64_t kTicksPerSecond = 960'000'000;
inline constexpr std::int64_t kTicksPerMicrosecond = kTicksPerSecond / 1'000'000;
inline constexpr std::int64_t kNever = INT64_MAX;

} // namespace vitrine::cores::riscpc
