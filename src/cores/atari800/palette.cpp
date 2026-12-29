// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: Altirra 4.40 src/Altirra/source/palettegenerator.cpp, gtia.cpp and gtiatables.cpp (the colour
//   generation, its default NTSC and PAL parameters and the XL's luminance ramp), GPL-2.0-or-later,
//   Copyright (C) 2008-2010 Avery Lee

#include "cores/atari800/palette.h"

#include <algorithm>
#include <cmath>

namespace vitrine::cores::atari800 {

namespace {

struct Params {
  double hue_start, hue_range, brightness, contrast, saturation, intensity;
  bool pal, match_srgb;
};

// The XL's luminance outputs (Altirra's least-squares fit of an 800XL's resistor bank).
constexpr double kLumaRamp[16] = {0.0,       0.0658340, 0.1435022, 0.2093362, 0.2750246, 0.3408586,
                                  0.4185267, 0.4843608, 0.5156392, 0.5814733, 0.6591414, 0.7249754,
                                  0.7906638, 0.8564978, 0.9341660, 1.0};

// PAL: each hue's phase delay (in hue steps) and inversion on even and odd lines; the TV averages the two.
struct PalPhase {
  double even, even_inv, odd, odd_inv;
};
constexpr PalPhase kPalPhase[15] = {
    {0, 1, 0, 1},   {1, 1, 1, 1},    {-6, -1, 2, 1}, {-5, -1, -5, -1}, {-4, -1, -4, -1},
    {-3, -1, -3, -1}, {-1, -1, -1, -1}, {0, -1, 0, -1}, {1, -1, 1, -1}, {-6, 1, 2, -1},
    {-4, 1, -4, 1}, {-3, 1, -3, 1},  {-2, 1, -2, 1}, {-1, 1, -1, 1},  {0, 1, 0, 1},
};

Params params_of(PaletteKind kind) {
  switch (kind) {
    case PaletteKind::NtscContemporary: return {-33.0, 24.0 * 15.0, -0.04, 1.04, 0.20, 1.0, false, true};
    case PaletteKind::Ntsc800: return {-57.0, 27.1 * 15.0, -0.04, 1.04, 0.20, 0.77, false, true};
    case PaletteKind::Pal: return {-12.0, 18.3 * 15.0, 0.0, 1.0, 0.29, 1.0, true, false};
    default: return {-57.0, 27.1 * 15.0, -0.04, 1.04, 0.20, 1.0, false, true};
  }
}

double srgb_encode(double v) {
  v = std::max(v, 0.0);
  return v < 0.0031308 ? v * 12.92 : 1.055 * std::pow(v, 1.0 / 2.4) - 0.055;
}

}  // namespace

std::array<std::uint32_t, 256> atari_palette(PaletteKind kind) {
  const Params p = params_of(kind);
  constexpr double kPi = 3.14159265358979323846;
  double angle = p.hue_start * kPi / 180.0;
  const double step = p.hue_range * kPi / (180.0 * 15.0);
  // NTSC primaries to XYZ, and XYZ to sRGB (SMPTE 170M and sRGB's matrices)
  constexpr double from_ntsc[3][3] = {{0.6068909, 0.1735011, 0.2003480},
                                      {0.2989164, 0.5865990, 0.1144845},
                                      {0.0000000, 0.0660957, 1.1162243}};
  constexpr double to_srgb[3][3] = {{3.2404542, -1.5371385, -0.4985314},
                                    {-0.9692660, 1.8760108, 0.0415560},
                                    {0.0556434, -0.2040259, 1.0572252}};
  std::array<std::uint32_t, 256> out{};
  for (int hue = 0; hue < 16; ++hue) {
    double i = 0, q = 0;
    if (hue != 0) {
      if (p.pal) {
        const auto& ph = kPalPhase[hue - 1];
        const double a2 = angle + step * ph.even, a3 = angle + step * ph.odd;
        i = (std::cos(a2) * ph.even_inv + std::cos(a3) * ph.odd_inv) * 0.5 * p.saturation;
        q = (std::sin(a2) * ph.even_inv + std::sin(a3) * ph.odd_inv) * 0.5 * p.saturation;
      } else {
        i = p.saturation * std::cos(angle);
        q = p.saturation * std::sin(angle);
        angle += step;
      }
    }
    const double cr = i * 0.956 + q * 0.621;
    const double cg = i * -0.272 + q * -0.647;
    const double cb = i * -1.107 + q * 1.704;
    for (int luma = 0; luma < 16; ++luma) {
      const double y = p.contrast * kLumaRamp[luma] + p.brightness;
      double rgb[3] = {y + cr, y + cg, y + cb};
      if (p.match_srgb) {
        double lin[3], xyz[3];
        for (int k = 0; k < 3; ++k) {
          lin[k] = std::pow(std::max(rgb[k], 0.0), 2.2);
        }
        for (int r = 0; r < 3; ++r) {
          xyz[r] = from_ntsc[r][0] * lin[0] + from_ntsc[r][1] * lin[1] + from_ntsc[r][2] * lin[2];
        }
        for (int r = 0; r < 3; ++r) {
          rgb[r] = srgb_encode(to_srgb[r][0] * xyz[0] + to_srgb[r][1] * xyz[1] + to_srgb[r][2] * xyz[2]);
        }
      }
      std::uint32_t c = 0xFF000000u;
      for (int k = 0; k < 3; ++k) {
        const double v = std::clamp(std::max(rgb[k], 0.0) * p.intensity, 0.0, 1.0);
        c |= static_cast<std::uint32_t>(std::lround(v * 255.0)) << (16 - 8 * k);
      }
      out[static_cast<std::size_t>(hue * 16 + luma)] = c;
    }
  }
  return out;
}

std::array<std::array<float, 3>, 256> atari_signal(PaletteKind kind) {
  const Params p = params_of(kind);
  constexpr double kPi = 3.14159265358979323846;
  const double start = p.hue_start * kPi / 180.0;
  const double step = p.hue_range * kPi / (180.0 * 15.0);
  // I and Q are U and V turned 33 degrees
  const double c33 = std::cos(33.0 * kPi / 180.0), s33 = std::sin(33.0 * kPi / 180.0);
  std::array<std::array<float, 3>, 256> out{};
  for (int hue = 0; hue < 16; ++hue) {
    double u = 0, v = 0;
    if (hue != 0) {
      const double a = start + step * (hue - 1);
      const double i = p.saturation * std::cos(a), q = p.saturation * std::sin(a);
      u = -i * s33 + q * c33;
      v = i * c33 + q * s33;
    }
    for (int luma = 0; luma < 16; ++luma) {
      const double y = std::clamp(p.contrast * kLumaRamp[luma] + p.brightness, 0.0, 1.0);
      out[static_cast<std::size_t>(hue * 16 + luma)] = {static_cast<float>(y), static_cast<float>(u),
                                                         static_cast<float>(v)};
    }
  }
  return out;
}

}  // namespace vitrine::cores::atari800
