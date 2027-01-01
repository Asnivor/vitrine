// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders: Dirk Best
// Derived from: MAME @ db241df3f0
//               src/devices/video/tea1002.cpp (the luminance, phase and amplitude tables and the -6 degree tint)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
//
// Colours evaluated from those tables: luminance (Y), phase and amplitude per index;
//   u = cos(phase - 6) * amplitude, v = sin(phase - 6) * amplitude;
//   R = Y + 1.14 V, G = Y - 0.395 U - 0.581 V, B = Y + 2.032 U, each clamped to 0..255.
// The values are written out rather than computed at run time so the picture is the same on every platform.

#include "devices/video/tea1002/tea1002.h"

namespace vitrine::devices {

Tea1002Signal tea1002_signal(std::uint32_t rgb) {
  const float r = static_cast<float>((rgb >> 16) & 0xFFu) / 255.0f;
  const float g = static_cast<float>((rgb >> 8) & 0xFFu) / 255.0f;
  const float b = static_cast<float>(rgb & 0xFFu) / 255.0f;
  const float y = 0.299f * r + 0.587f * g + 0.114f * b;
  return {y, b - y, r - y};
}

const std::array<std::uint32_t, 16>& tea1002_palette() {
  static const std::array<std::uint32_t, 16> kPalette = {
      0xFF000000u, // 0  black
      0xFFC3001Bu, // 1  red
      0xFF07BF00u, // 2  green
      0xFFC8B907u, // 3  yellow
      0xFF0006B7u, // 4  blue
      0xFFB700D1u, // 5  violet
      0xFF00C6A4u, // 6  light blue-green
      0xFFFFFFFFu, // 7  white
      0xFFBFBFBFu, // 8  light grey
      0xFF40A695u, // 9  blue-green
      0xFF832790u, // 10 magenta
      0xFF050D68u, // 11 dark blue
      0xFFB9B156u, // 12 light yellow
      0xFF3B972Eu, // 13 light green
      0xFF7E192Au, // 14 orange
      0xFF000000u, // 15 black (the light range's zero)
  };
  return kPalette;
}

} // namespace vitrine::devices
