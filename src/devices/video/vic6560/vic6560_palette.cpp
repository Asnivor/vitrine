// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: VICE (github.com/VICE-Team/svn-mirror @ 24875d3b), vice/src/vic20/vic-color.c (Tobias's
//   measurements of a 6561-101, the hand-tuned 6560 table) and vice/src/video/video-color.c (the decoding),
//   GPL-2.0-or-later

#include "devices/video/vic6560/vic6560_palette.h"

#include <algorithm>
#include <cmath>

namespace vitrine::devices {

namespace {

// A VICE colour entry: luma and saturation on a 0-256 scale, the angle, and the vector's direction (-1: the
// opposite angle; 0: no chroma).
struct Entry {
  float luma, angle, sat;
  int direction;
};
using Table = std::array<Entry, 16>;

Vic6560Signal resolve(const Entry& e, float phase) {
  Vic6560Signal s;
  s.luma = e.luma / 256.0f;
  if (e.direction == 0) {
    return s;
  }
  s.angle = e.angle + phase + (e.direction < 0 ? 180.0f : 0.0f);
  while (s.angle < 0.0f) {
    s.angle += 360.0f;
  }
  while (s.angle >= 360.0f) {
    s.angle -= 360.0f;
  }
  s.saturation = e.sat / 256.0f;
  return s;
}

std::array<Vic6560Signal, 16> resolve_all(const Table& t, float phase) {
  std::array<Vic6560Signal, 16> out{};
  for (std::size_t i = 0; i < 16; ++i) {
    out[i] = resolve(t[i], phase);
  }
  return out;
}

// Tobias's 6561-101: the mean, then the odd and the even lines (VICE's vic_colors_6561_101*).
constexpr Table k6561 = {{{0.000f * 256, 0.00f, 0.000f * 256, 0},
                          {1.000f * 256, 0.00f, 0.000f * 256, 0},
                          {0.295f * 256, 102.13f, 0.272f * 256, 1},
                          {0.738f * 256, 282.00f - 180.0f, 0.317f * 256, -1},
                          {0.428f * 256, 54.83f - 180.0f, 0.274f * 256, -1},
                          {0.650f * 256, 238.95f, 0.304f * 256, 1},
                          {0.273f * 256, 355.48f - 360.0f, 0.223f * 256, 1},
                          {0.815f * 256, 174.35f - 180.0f, 0.268f * 256, -1},
                          {0.480f * 256, 126.75f - 180.0f, 0.280f * 256, -1},
                          {0.758f * 256, 126.75f - 180.0f, 0.140f * 256, -1},
                          {0.705f * 256, 102.13f, 0.136f * 256, 1},
                          {0.888f * 256, 282.00f - 180.0f, 0.158f * 256, -1},
                          {0.748f * 256, 54.83f - 180.0f, 0.137f * 256, -1},
                          {0.845f * 256, 238.95f - 360.0f, 0.152f * 256, 1},
                          {0.660f * 256, 355.48f - 360.0f, 0.112f * 256, 1},
                          {0.943f * 256, 174.35f - 180.0f, 0.134f * 256, -1}}};
constexpr Table k6561Odd = {{{0.0000f * 256, 0.00f, 0.000f * 256, 0},
                             {1.0000f * 256, 0.00f, 0.000f * 256, 0},
                             {0.2950f * 256, 94.25f, 0.257f * 256, 1},
                             {0.7375f * 256, 267.25f - 180.0f, 0.302f * 256, -1},
                             {0.4275f * 256, 43.20f - 180.0f, 0.267f * 256, -1},
                             {0.6500f * 256, 223.20f, 0.312f * 256, 1},
                             {0.2725f * 256, 339.60f - 360.0f, 0.253f * 256, 1},
                             {0.8150f * 256, 168.60f - 180.0f, 0.313f * 256, -1},
                             {0.4800f * 256, 120.25f - 180.0f, 0.280f * 256, -1},
                             {0.7575f * 256, 150.25f - 180.0f, 0.140f * 256, -1},
                             {0.7050f * 256, 124.25f, 0.128f * 256, 1},
                             {0.8875f * 256, 297.25f - 180.0f, 0.151f * 256, -1},
                             {0.7475f * 256, 73.20f - 180.0f, 0.133f * 256, -1},
                             {0.8450f * 256, 253.20f - 360.0f, 0.156f * 256, 1},
                             {0.6600f * 256, 369.60f - 360.0f, 0.127f * 256, 1},
                             {0.9425f * 256, 198.60f - 180.0f, 0.157f * 256, -1}}};
constexpr Table k6561Even = {{{0.000f * 256, 0.00f, 0.000f * 256, 0},
                              {1.000f * 256, 0.00f, 0.000f * 256, 0},
                              {0.295f * 256, 110.00f, 0.287f * 256, 1},
                              {0.738f * 256, 296.75f - 180.0f, 0.332f * 256, -1},
                              {0.428f * 256, 66.45f - 180.0f, 0.282f * 256, -1},
                              {0.650f * 256, 254.70f, 0.297f * 256, 1},
                              {0.273f * 256, 371.35f - 360.0f, 0.193f * 256, 1},
                              {0.815f * 256, 180.10f - 180.0f, 0.223f * 256, -1},
                              {0.480f * 256, 133.25f - 180.0f, 0.280f * 256, -1},
                              {0.758f * 256, 103.25f - 180.0f, 0.140f * 256, -1},
                              {0.705f * 256, 80.00f, 0.143f * 256, 1},
                              {0.888f * 256, 266.75f - 180.0f, 0.166f * 256, -1},
                              {0.748f * 256, 36.45f - 180.0f, 0.141f * 256, -1},
                              {0.845f * 256, 224.70f - 360.0f, 0.148f * 256, 1},
                              {0.660f * 256, 341.35f - 360.0f, 0.097f * 256, 1},
                              {0.943f * 256, 150.10f - 180.0f, 0.112f * 256, -1}}};

// VICE's NTSC table: colodore's lumas, its chroma angles, a saturation of 48, the "normal" colours' 30-degree
// phase error, and the palette's phase of -9.5 degrees.
constexpr float kRed = 112.5f, kGreen = -112.5f, kBlue = 0.0f, kOrange = -45.0f, kSat = 48.0f, kError = 30.0f;
constexpr Table k6560 = {{{0.0f, kOrange, kSat, 0},
                          {256.0f, kOrange, kSat, 0},
                          {64.0f, kRed + kError, kSat, 1},
                          {192.0f, kRed + kError, kSat, -1},
                          {96.0f, kGreen + kError, kSat, -1},
                          {160.0f, kGreen + kError, kSat, 1},
                          {56.0f, kBlue + kError, kSat, 1},
                          {208.0f, kBlue + kError, kSat, -1},
                          {112.0f, kOrange + kError, kSat, -1},
                          {184.0f, kOrange, kSat, -1},
                          {168.0f, kRed, kSat, 1},
                          {224.0f, kRed, kSat, -1},
                          {184.0f, kGreen, kSat, -1},
                          {216.0f, kGreen, kSat, 1},
                          {152.0f, kBlue, kSat, 1},
                          {240.0f, kBlue, kSat, -1}}};
constexpr float kNtscPhase = -9.5f;

} // namespace

const Vic6560Signals& vic6560_signals(Vic6560::Chip chip) {
  static const Vic6560Signals pal = [] {
    Vic6560Signals s;
    s.mean = resolve_all(k6561, 0.0f);
    s.odd = resolve_all(k6561Odd, 0.0f);
    s.even = resolve_all(k6561Even, 0.0f);
    return s;
  }();
  static const Vic6560Signals ntsc = [] {
    Vic6560Signals s;
    s.mean = s.odd = s.even = resolve_all(k6560, kNtscPhase);
    return s;
  }();
  return chip == Vic6560::Chip::Pal6561 ? pal : ntsc;
}

std::array<std::uint32_t, 16> vic6560_rgb_palette(Vic6560::Chip chip) {
  constexpr double kPi = 3.14159265358979323846;
  const bool pal = chip == Vic6560::Chip::Pal6561;
  const auto& signals = vic6560_signals(chip).mean;
  const double source_gamma = pal ? 2.8 : 2.2;
  constexpr double kTargetGamma = 2.2;
  std::array<std::uint32_t, 16> out{};
  for (std::size_t i = 0; i < 16; ++i) {
    const Vic6560Signal& s = signals[i];
    const double y = s.luma * 255.0;
    const double sat = s.saturation * 255.0 / 1.75;  // (VICE's internal decoder's scale, as the VIC-II's)
    double r = y, g = y, b = y;
    if (pal) {
      const double a = s.angle * kPi / 180.0;
      const double cb = sat * std::cos(a) / 0.493111;
      const double cr = sat * std::sin(a) / 0.877283;
      r = y + 1.402 * cr;
      g = y - 0.344136 * cb - 0.714136 * cr;
      b = y + 1.772 * cb;
    } else {
      const double a = (s.angle - 100.0 / 3.0) * kPi / 180.0;
      const double ii = sat * std::sin(a);
      const double q = sat * std::cos(a);
      r = y + 1.630 * ii + 0.317 * q;
      g = y - 0.378 * ii - 0.466 * q;
      b = y - 1.089 * ii + 1.677 * q;
    }
    const auto encode = [&](double v) {
      v = std::clamp(v, 0.0, 255.0) / 255.0;
      v = std::pow(std::pow(v, source_gamma), 1.0 / kTargetGamma);
      return static_cast<std::uint32_t>(std::lround(std::clamp(v, 0.0, 1.0) * 255.0));
    };
    out[i] = 0xFF000000u | encode(r) << 16 | encode(g) << 8 | encode(b);
  }
  return out;
}

} // namespace vitrine::devices
