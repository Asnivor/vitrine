// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Andrei I. Holub
// Derived from: MAME @ db241df3f0 src/mame/sinclair/next/specnext.cpp (the video timings)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include <cstdint>

namespace vitrine::cores::specnext {

constexpr int kMasterHz = 28'000'000;
constexpr int kMasterPerPixel = 4; // a pixel of the 256 across: 7 MHz

// The machine timings of register &03, as it numbers them.
constexpr int kTiming48K = 1;
constexpr int kTiming128K = 2;
constexpr int kTimingPlus3 = 3;
constexpr int kTimingPentagon = 4;

// One field's shape. Everything horizontal is in 7 MHz pixels; a frame starts at the raster's line 0, pixel 0.
struct Timing {
  int line_pixels;
  int lines;
  int active_x; // the first of the 256 pixels
  int active_y; // the first of the 192 lines
  int interrupt_x;
  int interrupt_y;
  int interrupt_cycles; // how long the CPU's /INT is held, in its own cycles

  [[nodiscard]] constexpr int line_length() const { return line_pixels * kMasterPerPixel; }
  [[nodiscard]] constexpr int frame_length() const { return line_length() * lines; }
};

// The longest of them, the Pentagon's.
constexpr int kLongestFrame = 448 * 320 * kMasterPerPixel;

// The Pentagon's is always 50 Hz.
constexpr Timing timing_for(int machine, bool sixty_hz) {
  if (machine == kTimingPentagon) {
    return {448, 320, 128, 80, 439, 319, 36};
  }
  if (machine == kTiming48K) {
    return sixty_hz ? Timing{448, 264, 128, 40, 116, 0, 32} : Timing{448, 312, 128, 64, 116, 0, 32};
  }
  const bool plus3 = machine != kTiming128K;
  const int interrupt_x = plus3 ? 126 : 128;
  const int cycles = plus3 ? 32 : 36;
  return sixty_hz ? Timing{456, 264, 136, 40, interrupt_x, 0, cycles}
                  : Timing{456, 311, 136, 64, interrupt_x, 1, cycles};
}

} // namespace vitrine::cores::specnext
