// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The segments' order in the shift register follows MAME's NewBrain driver (src/mame/newbury/newbrain.cpp,
// BSD-3-Clause, Curt Coder) and was checked against the characters in the COP420's ROM.

#include "cores/newbrain/line_display.h"

#include <algorithm>

namespace vitrine::cores::newbrain {
namespace {

constexpr std::int64_t kGoesDarkAfter = 4'000'000 / 25; // two rounds of the display, in the machine's clock
constexpr std::uint32_t kLit = 0xFF54F2D0;
constexpr std::uint32_t kUnlit = 0xFF141C1A;

// A character in square units, 11 wide and 20 high. The picture's dots are not square: 832 of them are as wide as 384.
constexpr double kDotWidth = 384.0 / 832.0;
constexpr double kLeft = 4.0;
constexpr double kTop = 3.0;
constexpr double kRadius = 0.85;

struct Stroke {
  int bit; // in the shift register
  double x0, y0, x1, y1;
};
constexpr std::array<Stroke, 14> kStrokes = {{
    {15, 1.5, 0, 9.5, 0},      // top
    {14, 11, 1.5, 11, 8.5},    // upper right
    {8, 11, 11.5, 11, 18.5},   // lower right
    {0, 1.5, 20, 9.5, 20},     // bottom
    {4, 0, 11.5, 0, 18.5},     // lower left
    {6, 0, 1.5, 0, 8.5},       // upper left
    {5, 1.5, 10, 4, 10},       // the middle's left half
    {9, 7, 10, 9.5, 10},       // and its right half
    {10, 1.8, 2.5, 4.2, 8},    // the upper diagonals
    {13, 9.2, 2.5, 6.8, 8},    //
    {12, 5.5, 2, 5.5, 8.5},    // the upright, above
    {2, 5.5, 11.5, 5.5, 18},   // and below
    {3, 1.8, 17.5, 4.2, 12},   // the lower diagonals
    {1, 9.2, 17.5, 6.8, 12},   //
}};

double distance_squared(double x, double y, const Stroke& stroke) {
  const double dx = stroke.x1 - stroke.x0;
  const double dy = stroke.y1 - stroke.y0;
  const double along = std::clamp(((x - stroke.x0) * dx + (y - stroke.y0) * dy) / (dx * dx + dy * dy), 0.0, 1.0);
  const double away_x = x - stroke.x0 - along * dx;
  const double away_y = y - stroke.y0 - along * dy;
  return away_x * away_x + away_y * away_y;
}

} // namespace

LineDisplay::LineDisplay() {
  for (std::size_t segment = 0; segment < kSegments; ++segment) {
    for (int y = 0; y < kLines; ++y) {
      for (int x = 0; x < kDigitDots; ++x) {
        const double away = distance_squared((x + 0.5) * kDotWidth - kLeft, y + 0.5 - kTop, kStrokes[segment]);
        if (away < kRadius * kRadius) {
          shapes_[segment].push_back({x, y});
        }
      }
    }
  }
}

void LineDisplay::draw(std::int64_t now, std::uint32_t* out, int pitch) const {
  for (int index = 0; index < kDigits; ++index) {
    const auto digit = static_cast<std::size_t>(index);
    const bool dark = now - lit_at_[digit] > kGoesDarkAfter;
    // the dark ones first: where two meet, the light shows
    for (const bool light : {false, true}) {
      for (std::size_t segment = 0; segment < kSegments; ++segment) {
        const bool lit = !dark && ((digits_[digit] >> kStrokes[segment].bit) & 1) != 0;
        if (lit != light) {
          continue;
        }
        for (const Dot& dot : shapes_[segment]) {
          out[static_cast<std::ptrdiff_t>(dot.y) * pitch + index * kDigitDots + dot.x] = lit ? kLit : kUnlit;
        }
      }
    }
  }
}

void LineDisplay::sync_state(emu::StateArchive& archive) {
  archive.section("line_display", 1, [&] {
    archive.sync_array("digits", std::span(digits_));
    archive.sync_array("lit_at", std::span(lit_at_));
  });
}

} // namespace vitrine::cores::newbrain
