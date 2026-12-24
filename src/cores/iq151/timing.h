// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

namespace vitrine::cores::iq151 {

// Everything runs from the main board's 18.432 MHz crystal (OSC on the bus). The CPU takes a ninth of it.
inline constexpr int kClockHz = 18'432'000;
inline constexpr int kCpuDivider = 9;
inline constexpr int kLineClocks = 1152;
inline constexpr int kLines = 320;
inline constexpr int kFrameClocks = kLineClocks * kLines;
// The picture, from the start of the line and of the frame.
inline constexpr int kActiveClocks = 768;
inline constexpr int kActiveLines = 256;

} // namespace vitrine::cores::iq151
