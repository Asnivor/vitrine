// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>

namespace vitrine::cores::pc88va {

// Master time: 160 ticks to a clock of the processor's 7.9872 MHz, so that the timers' 3.9936 MHz, the sound chip's
// clock and the floppy controller's 4.8 MHz are whole numbers of ticks too.
inline constexpr std::int64_t kTicksPerSecond = 1'277'952'000;
inline constexpr std::int64_t kProcessorTicks = 160;
inline constexpr std::int64_t kProcessorHz = kTicksPerSecond / kProcessorTicks;

// Ticks to a millisecond.
inline constexpr std::int64_t kMillisecond = kTicksPerSecond / 1000;

} // namespace vitrine::cores::pc88va
