// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstdint>

namespace vitrine::devices {

// Fixed-palette RGB encoded for the television decoder: Y, B-Y and R-Y.
struct Tea1002Signal {
  float y = 0, b_y = 0, r_y = 0;
};
[[nodiscard]] Tea1002Signal tea1002_signal(std::uint32_t rgb);

// The colours the Mullard TEA1002 PAL colour encoder gives the Aquarius's 16 colour numbers, as 0xAARRGGBB.
// The encoder is a resistor-ladder DAC and PAL modulator: an index is a luminance (Y) and, for the colours, a
// phase and amplitude on the subcarrier, which a PAL decoder turns back into RGB. The table is MAME's
// tea1002.cpp (BSD-3-Clause, Dirk Best) evaluated once: its luminance, phase and amplitude tables with its -6
// degree tint, taken to RGB. Index 0 is black; 1-7 are the dark colours (red, green, yellow, blue, violet,
// blue-green, white) and 8-15 their light versions (light grey, blue-green, magenta, dark blue, light yellow,
// light green, orange, black). See README.md.
[[nodiscard]] const std::array<std::uint32_t, 16>& tea1002_palette();

} // namespace vitrine::devices
