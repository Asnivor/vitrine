// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace vitrine::frontend {

// The datacorder picture: a compact cassette whose reels turn as the tape plays. Everything is
// worked out from how far the tape has played, so the reels follow rewinds, block skips and
// savestate loads, and stand still when the tape stops. Header-only and SDL-free so it is
// unit-tested directly.
//
// The tape winds from the left reel onto the right at 4.76 cm/s. A reel's pack grows with the area
// of tape on it, so its radius is sqrt(hub² + k·t) and its angle the integral of speed / radius.
// The cassette is the shortest standard length (C10 to C90) the tape fits on. Short cassettes are
// drawn as if their tape were thicker, so a full side always fills the reel to at least 20mm.
struct Cassette {
  double left_degrees = 0;   // CSS rotate() angles: both reels turn anticlockwise
  double right_degrees = 0;
  double left_scale = 0;     // pack radius over a full C90 pack's
  double right_scale = 0;
  int counter = 0;           // the deck's three-digit counter: take-up reel turns
  int minutes = 0;           // the cassette: C10, C15...
};

namespace cassette_detail {
inline constexpr double kSpeed = 47.625;       // mm/s
inline constexpr double kHub = 11.0;           // mm
inline constexpr double kFullC90 = 25.0;       // mm: a C90 side's full pack
inline constexpr double kSideC90 = 45 * 60.0;  // s
inline constexpr double kArea = (kFullC90 * kFullC90 - kHub * kHub) / kSideC90;  // mm² per second
inline constexpr double kFullest = 20.0;       // mm: the smallest full pack drawn
inline constexpr double kPi = 3.14159265358979323846;
inline constexpr std::array<int, 7> kLengths{10, 15, 20, 30, 46, 60, 90};  // minutes, both sides
} // namespace cassette_detail

[[nodiscard]] inline Cassette cassette_at(double position_seconds, double length_seconds) {
  using namespace cassette_detail;
  Cassette c;
  c.minutes = kLengths.back();
  for (const int m : kLengths) {
    if (length_seconds <= m * 30.0) {
      c.minutes = m;
      break;
    }
  }
  const double side = c.minutes * 30.0;
  const double t = std::clamp(position_seconds, 0.0, side);
  const double full = std::max(std::sqrt(kHub * kHub + kArea * side), kFullest);
  const double area = (full * full - kHub * kHub) / side;
  const double left = std::sqrt(full * full - area * t);
  const double right = std::sqrt(kHub * kHub + area * t);
  // d(angle) = speed dt / r; integrated: 2 speed / k * (change in r)
  const double left_turn = 2 * kSpeed / area * (full - left);
  const double right_turn = 2 * kSpeed / area * (right - kHub);
  const auto degrees = [](double radians) { return -std::fmod(radians * 180 / kPi, 360.0); };
  c.left_degrees = degrees(left_turn);
  c.right_degrees = degrees(right_turn);
  c.left_scale = left / kFullC90;
  c.right_scale = right / kFullC90;
  c.counter = static_cast<int>(right_turn / (2 * kPi)) % 1000;
  return c;
}

} // namespace vitrine::frontend
