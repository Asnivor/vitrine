// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: VICE (github.com/VICE-Team/svn-mirror @ 24875d3b), vice/src/vic20/vic-color.c (Tobias's
//   measurements of a 6561-101, the hand-tuned 6560 table) and vice/src/video/video-color.c (the decoding),
//   GPL-2.0-or-later

#pragma once

#include "devices/video/vic6560/vic6560.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// One of the VIC's 16 colours as a signal: luma from black (0) to white (1), and chroma as an angle (degrees,
// against the burst) and an amplitude on the luma's scale (0 for black and white).
struct Vic6560Signal {
  float luma = 0;
  float angle = 0;
  float saturation = 0;
};

// What the chip puts out: `mean` as a PAL delay line shows it; `odd` and `even` each line type's own (PAL's
// alternating lines differ). The 6561-101's are Tobias's measurements (VICE's TOBIAS_COLORS); the 6560's are
// VICE's hand-tuned table (no NTSC chip has been measured): colodore's lumas, the hues 30 degrees off for colours
// 2-8 ("the 'normal' colors have a phase error on NTSC compared to their lighter variations").
struct Vic6560Signals {
  std::array<Vic6560Signal, 16> mean{};
  std::array<Vic6560Signal, 16> odd{};
  std::array<Vic6560Signal, 16> even{};
};
[[nodiscard]] const Vic6560Signals& vic6560_signals(Vic6560::Chip chip);

// A clean decode to sRGB (no monitor): PAL by YUV, NTSC by YIQ (VICE's matrices), the CRT's gamma (2.8 PAL, 2.2
// NTSC) to sRGB's.
[[nodiscard]] std::array<std::uint32_t, 16> vic6560_rgb_palette(Vic6560::Chip chip);

} // namespace vitrine::devices
