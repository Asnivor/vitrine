// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// Copyright (C) 2003-2017 Istvan Varga <istvanv@users.sourceforge.net>
// Derived from: plus4emu (github.com/istvan-v/plus4emu) @ 939e65233b
//               src/ted_api.cpp and src/display.cpp, GPL-2.0-or-later; VICE
//   data/PLUS4/colodore_ted.vpl and yape-pal.vpl (the palettes' colours), GPL-2.0-or-later.
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later.

#include "devices/video/ted7360/ted7360_palette.h"

#include <algorithm>
#include <cmath>

namespace vitrine::devices {

namespace {

// The eight luminances (and black), as voltages measured on the chip's output.
constexpr float kBrightnessToY[9] = {2.00f, 2.42f, 2.60f, 2.70f, 2.90f, 3.35f, 3.75f, 4.10f, 4.80f};
// Each hue's chroma phase in degrees.
constexpr float kPhasePal[16] = {0.0f,   0.0f,   103.0f, 283.0f, 53.0f,  240.0f, 347.0f, 167.0f,
                                 130.0f, 148.0f, 195.0f, 83.0f,  265.0f, 323.0f, 3.0f,   213.0f};
constexpr float kPhaseNtsc[16] = {0.0f,   0.0f,   103.0f, 283.0f, 53.0f,  240.0f, 347.0f, 167.0f,
                                  125.0f, 148.0f, 195.0f, 83.0f,  265.0f, 323.0f, 23.0f,  213.0f};

// VICE's TED palettes (data/PLUS4, GPL-2.0-or-later): Colodore's measurements (PAL), and YAPE's colours (taken from a
// YAPE screenshot), as RGB.
constexpr std::uint32_t kColodore[128] = {
    0x000000, 0x171717, 0x46070A, 0x002A26, 0x3E0246, 0x003300, 0x0F0D70, 0x1F2100,
    0x3E0E00, 0x301700, 0x0F2B00, 0x460326, 0x00310A, 0x031761, 0x1F0770, 0x033100,
    0x000000, 0x262626, 0x591417, 0x013B37, 0x510C59, 0x054501, 0x1E1C85, 0x303200,
    0x511C01, 0x422700, 0x1E3C00, 0x590E37, 0x014217, 0x0F2675, 0x301385, 0x0F4300,
    0x000000, 0x373737, 0x6D2327, 0x0C4E49, 0x641B6D, 0x12580C, 0x2E2C9B, 0x414400,
    0x642C0C, 0x553800, 0x2E4E00, 0x6D1D49, 0x0C5527, 0x1D378A, 0x41229B, 0x1D5600,
    0x000000, 0x4A4A4A, 0x813338, 0x1A615D, 0x792A82, 0x206C1A, 0x3F3DB1, 0x545700,
    0x793D1A, 0x684A07, 0x3F6200, 0x812D5D, 0x1A6938, 0x2D49A0, 0x5433B1, 0x2D6907,
    0x000000, 0x7B7B7B, 0xB86267, 0x449690, 0xAF58B9, 0x4CA144, 0x706DEB, 0x878A1F,
    0xAF6E44, 0x9D7C2B, 0x70961F, 0xB85A90, 0x449E67, 0x5B7BD9, 0x8762EB, 0x5B9E2B,
    0x000000, 0x9B9B9B, 0xDB8186, 0x61B7B1, 0xD176DC, 0x69C360, 0x8F8CFF, 0xA8AB38,
    0xD18D60, 0xBF9C45, 0x8FB738, 0xDB79B1, 0x61C086, 0x799BFD, 0xA880FF, 0x79C045,
    0x000000, 0xE0E0E0, 0xFFC3C9, 0xA0FEF8, 0xFFB7FF, 0xA9FF9F, 0xD3D0FF, 0xEDF171,
    0xFFD19F, 0xFFE081, 0xD3FE71, 0xFFBAF8, 0xA0FFC9, 0xBBE0FF, 0xEDC3FF, 0xBBFF81,
    0x000000, 0xFFFFFF, 0xFFFFFF, 0xFDFFFF, 0xFFFFFF, 0xFFFFFD, 0xFFFFFF, 0xFFFFC9,
    0xFFFFFD, 0xFFFFDB, 0xFFFFC9, 0xFFFFFF, 0xFDFFFF, 0xFFFFFF, 0xFFFFFF, 0xFFFFDB,
};
constexpr std::uint32_t kYapePal[128] = {
    0x000000, 0x272727, 0x600F10, 0x00403F, 0x560466, 0x004B00, 0x1A1A8C, 0x353400,
    0x531E00, 0x472800, 0x184300, 0x610834, 0x00471E, 0x04297A, 0x28138F, 0x084800,
    0x000000, 0x373737, 0x6F1E1F, 0x004F4E, 0x651375, 0x045A05, 0x2A2A9C, 0x444400,
    0x632E00, 0x563800, 0x285200, 0x701743, 0x00562E, 0x14388A, 0x38229E, 0x175800,
    0x000000, 0x434343, 0x7C2B2C, 0x0B5C5B, 0x722082, 0x116711, 0x3637A8, 0x515000,
    0x6F3A00, 0x634400, 0x345F00, 0x7D2450, 0x0A633A, 0x214596, 0x452FAB, 0x246500,
    0x000000, 0x555555, 0x8D3C3D, 0x1C6D6C, 0x833193, 0x227822, 0x4748B9, 0x626100,
    0x804B11, 0x745500, 0x457000, 0x8E3561, 0x1B744B, 0x3256A7, 0x5640BC, 0x357600,
    0x000000, 0x797979, 0xB26162, 0x409190, 0xA755B7, 0x469D47, 0x6C6CDE, 0x868614,
    0xA57035, 0x997A22, 0x6A9415, 0xB35986, 0x3F9870, 0x567BCC, 0x7A64E1, 0x599A22,
    0x000000, 0xA9A9A9, 0xE19091, 0x70C1C0, 0xD785E7, 0x76CC76, 0x9C9CFF, 0xB6B644,
    0xD5A065, 0xC8A952, 0x9AC445, 0xE289B5, 0x6FC8A0, 0x86AAFB, 0xAA94FF, 0x89CA52,
    0x000000, 0xC7C7C7, 0xFFAFB0, 0x8FE0DF, 0xF6A3FF, 0x94EB95, 0xBABAFF, 0xD4D462,
    0xF3BE83, 0xE7C870, 0xB8E263, 0xFFA7D4, 0x8DE7BE, 0xA4C9FF, 0xC8B3FF, 0xA8E870,
    0x000000, 0xFAFAFA, 0xFFE2E3, 0xC2FFFF, 0xFFD6FF, 0xC7FFC8, 0xEDEDFF, 0xFFFF95,
    0xFFF1B6, 0xFFFBA3, 0xEBFF96, 0xFFDAFF, 0xC0FFF1, 0xD7FCFF, 0xFBE6FF, 0xDBFFA3,
};

} // namespace

TedSignal ted_signal(std::uint8_t colour, bool ntsc) {
  constexpr float kYMin = 0.033f, kYMax = 0.956f;
  const int c = colour & 0x0F;
  const int b = (colour & 0x70) >> 4;
  TedSignal s;
  s.y = kBrightnessToY[c != 0 ? b + 1 : 0] - kBrightnessToY[0];
  s.y = s.y * (kYMax - kYMin) / (kBrightnessToY[8] - kBrightnessToY[0]) + kYMin;
  if (c > 1) {
    // (in double precision: the single-precision functions differ between C libraries, and with them a colour)
    const double phase = (ntsc ? kPhaseNtsc[c] : kPhasePal[c]) * (3.14159265358979 / 180.0);
    s.u = static_cast<float>(std::cos(phase)) * 0.19f;
    s.v = static_cast<float>(std::sin(phase)) * 0.19f;
  }
  return s;
}

std::array<std::uint32_t, 128> ted_rgb_palette(bool ntsc, TedPalette palette) {
  std::array<std::uint32_t, 128> out{};
  if (palette != TedPalette::Plus4emu) {
    const std::uint32_t* p = palette == TedPalette::Colodore ? kColodore : kYapePal;
    for (std::size_t i = 0; i < 128; ++i) {
      out[i] = 0xFF000000u | p[i];
    }
    return out;
  }
  const auto to8 = [](float x) {
    return static_cast<std::uint32_t>(std::lround(std::clamp(x, 0.0f, 1.0f) * 255.0f));
  };
  for (int i = 0; i < 128; ++i) {
    const auto s = ted_signal(static_cast<std::uint8_t>(i), ntsc);
    // R = Y + V / 0.877, B = Y + U / 0.492, G from the luma equation
    const float r = s.y + s.v / 0.877f;
    const float g = s.y + s.u * (-0.114f / (0.492f * 0.587f)) + s.v * (-0.299f / (0.877f * 0.587f));
    const float bl = s.y + s.u / 0.492f;
    out[static_cast<std::size_t>(i)] = 0xFF000000u | to8(r) << 16 | to8(g) << 8 | to8(bl);
  }
  return out;
}

} // namespace vitrine::devices
