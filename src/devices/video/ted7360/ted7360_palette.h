// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// Copyright (C) 2003-2017 Istvan Varga <istvanv@users.sourceforge.net>
// Derived from: plus4emu (github.com/istvan-v/plus4emu) @ 939e65233b src/ted_api.cpp (TED7360::convertPixelToYUV) and
//   src/display.cpp (the YUV to RGB conversion), GPL-2.0-or-later.
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later.

#pragma once

#include <array>
#include <cstdint>

namespace vitrine::devices {

// A TED colour byte (bits 0-3 the hue, 4-6 the luminance) as the chip's signal: luma 0-1 and the chroma's U and V
// (PAL's scaling). Hue 0 is black at every luminance; hue 1 is grey (no chroma). NTSC's hues 8 (orange) and 14
// (light blue) sit at other phases (plus4emu's measurements).
struct TedSignal {
  float y = 0, u = 0, v = 0;
};
[[nodiscard]] TedSignal ted_signal(std::uint8_t colour, bool ntsc);

// The 128 colours (121 distinct: hue 0 is black at all eight luminances) as ARGB: plus4emu's (the chip's measured
// signal, decoded as a PAL or NTSC monitor shows it), Colodore's (PAL measurements, from VICE) or YAPE's (from VICE).
enum class TedPalette { Plus4emu, Colodore, Yape };
[[nodiscard]] std::array<std::uint32_t, 128> ted_rgb_palette(bool ntsc, TedPalette palette = TedPalette::Plus4emu);

} // namespace vitrine::devices
