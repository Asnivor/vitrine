// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>

namespace vitrine::cores::pc98 {

// Master time. Every clock on the board but the picture's comes from a 1.9968 or a 2.4576 MHz family, and this is a
// multiple of both and of the processors' 8, 9.8, 12, 16, 20, 25 and 33 MHz.
inline constexpr std::int64_t kTicksPerSecond = 1'277'952'000;

// Ticks to a millisecond, and to a microsecond (rounded up).
inline constexpr std::int64_t kMillisecond = kTicksPerSecond / 1000;
inline constexpr std::int64_t kMicrosecond = kTicksPerSecond / 1'000'000 + 1;

} // namespace vitrine::cores::pc98
