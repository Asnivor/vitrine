// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: VICE (github.com/VICE-Team/svn-mirror) @ 24875d3bab, vice/src/vicii/vicii-color.c (the measurements by
//   Marko Makela (luma voltages) and Tobias (chroma), John Selck, Philip "Pepto" Timmermann) and
//   vice/src/video/video-color.c (the decoding), GPL-2.0-or-later

#include "devices/video/vic2/vic2_palette.h"

#include <algorithm>
#include <cmath>

namespace vitrine::devices {

namespace {

// The 16 colours' luma steps: which of a revision's levels each uses.
//                                       Bk Wh Rd Cy Pu Gr Bl Ye Or Br LR DG MG LG LB LG
constexpr std::array<int, 16> kLevel9 = {0, 8, 2, 6, 3, 5, 1, 7, 3, 1, 5, 2, 4, 7, 4, 6};
constexpr std::array<int, 16> kLevel5 = {0, 4, 1, 3, 2, 2, 1, 3, 2, 1, 2, 1, 2, 3, 2, 3};

// Marko Makela's measurements (mV), black first and white last.
constexpr std::array<float, 5> kVolts6567R56A = {560, 840, 1180, 1500, 1825};
constexpr std::array<float, 9> kVolts6567R8 = {590, 860, 950, 1030, 1160, 1210, 1380, 1560, 1825};
constexpr std::array<float, 5> kVolts6569R1 = {630, 900, 1260, 1560, 1850};
constexpr std::array<float, 9> kVolts6569R3 = {700, 1020, 1090, 1180, 1300, 1340, 1480, 1620, 1850};
// Tobias's 8565R2 levels (fractions of black to white).
constexpr std::array<float, 9> kLevels8565 = {0.000f, 0.237f, 0.306f, 0.363f, 0.461f, 0.500f, 0.639f, 0.763f, 1.000f};

// Tobias's chroma: angle (degrees) and saturation (of black-to-white) per colour; the greys 0. VICE's
// tables give some as the opposite angle with an inverted direction; these are the resolved vectors.
struct Chroma {
  float angle;
  float sat;
};
using ChromaTable = std::array<Chroma, 16>;

// one chroma per hue; the light and dark versions of a hue share it
constexpr ChromaTable make_chroma(Chroma red, Chroma cyan, Chroma purple, Chroma green, Chroma blue, Chroma yellow,
                                  Chroma orange, Chroma brown) {
  const Chroma grey{0, 0};
  return {grey, grey, red, cyan, purple, green, blue, yellow, orange, brown, red, grey, grey, green, blue, grey};
}

// 6569R1
constexpr ChromaTable kChroma6569R1 = make_chroma({95.50f, 0.217f}, {275.50f, 0.210f}, {54.00f, 0.219f},
                                                  {241.70f, 0.213f}, {355.60f, 0.217f}, {175.60f, 0.211f},
                                                  {128.25f, 0.217f}, {146.50f, 0.214f});
constexpr ChromaTable kChroma6569R1Even = make_chroma({89.00f, 0.202f}, {269.25f, 0.191f}, {48.50f, 0.226f},
                                                      {235.45f, 0.222f}, {347.60f, 0.234f}, {168.60f, 0.231f},
                                                      {122.00f, 0.213f}, {140.00f, 0.226f});
constexpr ChromaTable kChroma6569R1Odd = make_chroma({102.00f, 0.232f}, {281.75f, 0.228f}, {59.50f, 0.211f},
                                                     {247.95f, 0.205f}, {363.60f, 0.200f}, {182.60f, 0.191f},
                                                     {134.50f, 0.221f}, {153.00f, 0.202f});
// 6569R5 (the 6569R1's chroma, Tobias found, with the later chips' lumas)
constexpr const ChromaTable& kChroma6569R5 = kChroma6569R1;
constexpr const ChromaTable& kChroma6569R5Even = kChroma6569R1Even;
constexpr const ChromaTable& kChroma6569R5Odd = kChroma6569R1Odd;
// 8565R2
constexpr ChromaTable kChroma8565 = make_chroma({102.50f, 0.214f}, {281.50f, 0.216f}, {51.00f, 0.214f},
                                                {238.70f, 0.214f}, {345.10f, 0.214f}, {165.10f, 0.214f},
                                                {126.00f, 0.213f}, {146.00f, 0.213f});
constexpr ChromaTable kChroma8565Even = make_chroma({93.50f, 0.212f}, {273.00f, 0.215f}, {43.00f, 0.214f},
                                                    {231.70f, 0.216f}, {335.60f, 0.215f}, {169.60f, 0.215f},
                                                    {120.00f, 0.211f}, {146.50f, 0.212f});
constexpr ChromaTable kChroma8565Odd = make_chroma({111.50f, 0.215f}, {290.00f, 0.217f}, {59.00f, 0.213f},
                                                   {245.70f, 0.212f}, {354.60f, 0.213f}, {160.60f, 0.214f},
                                                   {132.00f, 0.215f}, {145.50f, 0.213f});

template <std::size_t N>
std::array<float, 16> lumas_from_volts(const std::array<float, N>& volts) {
  std::array<float, 16> out{};
  const auto& level = N == 5 ? kLevel5 : kLevel9;
  for (std::size_t i = 0; i < 16; ++i) {
    out[i] = (volts[static_cast<std::size_t>(level[i])] - volts[0]) / (volts[N - 1] - volts[0]);
  }
  return out;
}

std::array<float, 16> lumas_from_levels(const std::array<float, 9>& levels) {
  std::array<float, 16> out{};
  for (std::size_t i = 0; i < 16; ++i) {
    out[i] = levels[static_cast<std::size_t>(kLevel9[i])];
  }
  return out;
}

std::array<Vic2Signal, 16> combine(const std::array<float, 16>& luma, const ChromaTable& chroma) {
  std::array<Vic2Signal, 16> out{};
  for (std::size_t i = 0; i < 16; ++i) {
    out[i] = {luma[i], chroma[i].angle, chroma[i].sat};
  }
  return out;
}

Vic2Signals make_signals(const std::array<float, 16>& luma, const ChromaTable& mean, const ChromaTable& odd,
                         const ChromaTable& even) {
  return {combine(luma, mean), combine(luma, odd), combine(luma, even)};
}

} // namespace

const Vic2Signals& vic2_signals(Vic2Revision revision) {
  static const Vic2Signals r56a =
      make_signals(lumas_from_volts(kVolts6567R56A), kChroma6569R1, kChroma6569R1Odd, kChroma6569R1Even);
  static const Vic2Signals r8 =
      make_signals(lumas_from_volts(kVolts6567R8), kChroma6569R5, kChroma6569R5Odd, kChroma6569R5Even);
  static const Vic2Signals r1 =
      make_signals(lumas_from_volts(kVolts6569R1), kChroma6569R1, kChroma6569R1Odd, kChroma6569R1Even);
  static const Vic2Signals r3 =
      make_signals(lumas_from_volts(kVolts6569R3), kChroma6569R5, kChroma6569R5Odd, kChroma6569R5Even);
  static const Vic2Signals c8565 =
      make_signals(lumas_from_levels(kLevels8565), kChroma8565, kChroma8565Odd, kChroma8565Even);
  switch (revision) {
    case Vic2Revision::Ntsc6567R56A:
      return r56a;
    case Vic2Revision::Ntsc6567R8:
      return r8;
    case Vic2Revision::Pal6569R1:
      return r1;
    case Vic2Revision::Pal6569R3:
    case Vic2Revision::PalN6572:  // (unmeasured: VICE, with Tobias's colours, gives it the 6569's)
      return r3;
    default:
      return c8565;
  }
}

std::array<std::uint32_t, 16> vic2_rgb_palette(Vic2Revision revision, const Vic2DecodeControls& controls) {
  constexpr double kPi = 3.14159265358979323846;
  const bool pal = revision == Vic2Revision::Pal6569R1 || revision == Vic2Revision::Pal6569R3 ||
                   revision == Vic2Revision::Pal8565 || revision == Vic2Revision::PalN6572;
  const auto& signals = vic2_signals(revision).mean;
  const double source_gamma = pal ? 2.8 : 2.2;
  constexpr double kTargetGamma = 2.2;
  std::array<std::uint32_t, 16> out{};
  for (std::size_t i = 0; i < 16; ++i) {
    const Vic2Signal& s = signals[i];
    const double y = (s.luma + controls.brightness) * controls.contrast * 255.0;
    // VICE scales its measured saturation by 1/1.75 for its internal decoder
    const double sat = s.saturation * 255.0 / 1.75 * controls.saturation;
    double r = y;
    double g = y;
    double b = y;
    if (pal) {
      const double a = (s.angle + controls.tint) * kPi / 180.0;
      const double cb = sat * std::cos(a) / 0.493111;  // U to Cb
      const double cr = sat * std::sin(a) / 0.877283;  // V to Cr
      r = y + 1.402 * cr;
      g = y - 0.344136 * cb - 0.714136 * cr;
      b = y + 1.772 * cb;
    } else {
      const double a = (s.angle + controls.tint - 100.0 / 3.0) * kPi / 180.0;
      const double ii = sat * std::sin(a);
      const double q = sat * std::cos(a);
      // the SONY matrix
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
