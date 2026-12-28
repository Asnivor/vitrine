// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: VICE (github.com/VICE-Team/svn-mirror) @ 24875d3bab, vice/src/vicii/vicii-color.c (the measurements by
//   Marko Makela (luma voltages) and Tobias (chroma), John Selck, Philip "Pepto" Timmermann) and
//   vice/src/video/video-color.c (the decoding), GPL-2.0-or-later

#pragma once

#include "devices/video/vic2/vic2.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// What one of the VIC-II's 16 colours is as a signal: its luma between black (0) and white (1), and its
// chroma as an angle (degrees, against the colour burst) and an amplitude (on the same scale as luma;
// 0 for the greys). Each revision's own, from measurements of real chips. PAL chips' chroma differs
// between odd and even lines (the phase alternation's errors, which a PAL monitor's delay line
// averages); `odd` and `even` give each, `mean` what the delay line shows.
struct Vic2Signal {
  float luma = 0;
  float angle = 0;
  float saturation = 0;
};

struct Vic2Signals {
  std::array<Vic2Signal, 16> mean{};
  std::array<Vic2Signal, 16> odd{};
  std::array<Vic2Signal, 16> even{};
};

// The signals a revision outputs:
// - luma: Marko Makela's voltage measurements, black to white, for the 6567R56A, 6567R8, 6569R1 and
//   6569R3 (the 6567R56A and 6569R1 have 5 levels, the others 9). The 856x's are not measured: Tobias's
//   8565R2 levels.
// - chroma: Tobias's measurements of a 6569R1 (for the 6569R1 and 6567R56A), a 6569R5 (for the 6569R3
//   and 6567R8) and an 8565R2 (for the 8565 and 8562). No NTSC chip's chroma has been measured; the NTSC
//   chips use their PAL contemporaries', as VICE does (docs/c64.md §3.2).
[[nodiscard]] const Vic2Signals& vic2_signals(Vic2Revision revision);

// A clean decode to sRGB, as a monitor without its own character would show the signals: PAL by YUV
// (the delay line's mean), NTSC by YIQ, VICE's matrices; the CRT's gamma (2.8 for PAL, 2.2 for NTSC, as
// colodore takes them) to sRGB's 2.2. Picture controls at their neutral 1.0 (brightness 0).
struct Vic2DecodeControls {
  float brightness = 0.0f;  // added to luma (-1 .. 1)
  float contrast = 1.0f;
  float saturation = 1.0f;
  float tint = 0.0f;        // degrees (NTSC's hue control)
};
[[nodiscard]] std::array<std::uint32_t, 16> vic2_rgb_palette(Vic2Revision revision,
                                                            const Vic2DecodeControls& controls = {});

} // namespace vitrine::devices
