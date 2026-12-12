// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// Copyright (C) 2003-2017 Istvan Varga <istvanv@users.sourceforge.net>
// Derived from: plus4emu (github.com/istvan-v/plus4emu) src/ted_api.cpp and src/display.cpp, GPL-2.0-or-later.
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

} // namespace

TedSignal ted_signal(std::uint8_t colour, bool ntsc) {
  constexpr float kYMin = 0.033f, kYMax = 0.956f;
  const int c = colour & 0x0F;
  const int b = (colour & 0x70) >> 4;
  TedSignal s;
  s.y = kBrightnessToY[c != 0 ? b + 1 : 0] - kBrightnessToY[0];
  s.y = s.y * (kYMax - kYMin) / (kBrightnessToY[8] - kBrightnessToY[0]) + kYMin;
  if (c > 1) {
    const float phase = (ntsc ? kPhaseNtsc[c] : kPhasePal[c]) * (3.14159265f / 180.0f);
    s.u = static_cast<float>(std::cos(phase)) * 0.19f;
    s.v = static_cast<float>(std::sin(phase)) * 0.19f;
  }
  return s;
}

std::array<std::uint32_t, 128> ted_rgb_palette(bool ntsc) {
  std::array<std::uint32_t, 128> out{};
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
