// SPDX-License-Identifier: Unlicense AND GPL-3.0-or-later
// Derived from: MartyPC frontends' composite_new.rs @ 05c0d08 (github.com/dbalsom/martypc), Andrew Jenner's
// (reenigne's)
//   sampled chroma multiplexer algorithm, which its author put in the public domain
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/composite.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace vitrine::cores::ibmpc {
namespace {

constexpr std::array<std::uint8_t, 256> kChromaMultiplexer{
    2,   2,   2,   2,   114, 174, 4,   3,   2,   1,   133, 135, 2,   113, 150, 4,   133, 2,   1,   99,  151, 152,
    2,   1,   3,   2,   96,  136, 151, 152, 151, 152, 2,   56,  62,  4,   111, 250, 118, 4,   0,   51,  207, 137,
    1,   171, 209, 5,   140, 50,  54,  100, 133, 202, 57,  4,   2,   50,  153, 149, 128, 198, 198, 135, 32,  1,
    36,  81,  147, 158, 1,   42,  33,  1,   210, 254, 34,  109, 169, 77,  177, 2,   0,   165, 189, 154, 3,   44,
    33,  0,   91,  197, 178, 142, 144, 192, 4,   2,   61,  67,  117, 151, 112, 83,  4,   0,   249, 255, 3,   107,
    249, 117, 147, 1,   50,  162, 143, 141, 52,  54,  3,   0,   145, 206, 124, 123, 192, 193, 72,  78,  2,   0,
    159, 208, 4,   0,   53,  58,  164, 159, 37,  159, 171, 1,   248, 117, 4,   98,  212, 218, 5,   2,   54,  59,
    93,  121, 176, 181, 134, 130, 1,   61,  31,  0,   160, 255, 34,  1,   1,   58,  197, 166, 0,   177, 194, 2,
    162, 111, 34,  96,  205, 253, 32,  1,   1,   57,  123, 125, 119, 188, 150, 112, 78,  4,   0,   75,  166, 180,
    20,  38,  78,  1,   143, 246, 42,  113, 156, 37,  252, 4,   1,   188, 175, 129, 1,   37,  118, 4,   88,  249,
    202, 150, 145, 200, 61,  59,  60,  60,  228, 252, 117, 77,  60,  58,  248, 251, 81,  212, 254, 107, 198, 59,
    58,  169, 250, 251, 81,  80,  100, 58,  154, 250, 251, 252, 252, 252};
constexpr std::array<double, 4> kIntensity{77.175381, 88.654656, 166.564623, 174.228438};
constexpr int kLongestLine = 1024;

double new_card_level(double chroma, double i, double r, double g, double b) {
  return chroma / 0.72 * 0.29 + i / 0.28 * 0.32 + r / 0.28 * 0.1 + g / 0.28 * 0.22 + b / 0.28 * 0.07;
}

std::uint32_t to_byte(int value) { return static_cast<std::uint32_t>(std::clamp(value >> 13, 0, 255)); }

std::size_t mode_index(CompositeDecoder::Mode mode) { return (mode.color_burst ? 1U : 0U) | (mode.text_80 ? 2U : 0U); }

} // namespace

CompositeDecoder::CompositeDecoder(bool new_card) {
  for (const bool text_80 : {false, true}) {
    for (const bool burst : {false, true}) {
      const Mode mode{burst, text_80};
      tables_[mode_index(mode)] = make_tables(new_card, mode);
    }
  }
}

CompositeDecoder::Tables CompositeDecoder::make_tables(bool new_card, Mode mode) {
  Tables tables;
  double lowest = kChromaMultiplexer.front() + kIntensity.front();
  double highest = kChromaMultiplexer.back() + kIntensity.back();
  if (new_card) {
    const double dark = kIntensity.front();
    const double bright = kIntensity.back();
    lowest = new_card_level(kChromaMultiplexer.front(), dark, dark, dark, dark);
    highest = new_card_level(kChromaMultiplexer.back(), bright, bright, bright, bright);
  }
  double contrast = 256.0 / (highest - lowest);
  // The later card wants its picture 20% stronger and a little darker.
  const double brightness = -lowest * contrast - (new_card ? 50.0 : 0.0);
  contrast *= new_card ? 1.2 : 1.0;
  const double saturation = new_card ? 4.35 : 2.9;

  for (std::size_t x = 0; x < tables.samples.size(); ++x) {
    const std::size_t phase = x & 3;
    const std::size_t right = x >> 2 & 15;
    const std::size_t left = x >> 6 & 15;
    // Without the burst the multiplexer gets black or white.
    const std::size_t right_hue = mode.color_burst ? right & 7 : (right & 7) != 0 ? 7 : 0;
    const std::size_t left_hue = mode.color_burst ? left & 7 : (left & 7) != 0 ? 7 : 0;
    const double chroma = kChromaMultiplexer[left_hue << 5 | right_hue << 2 | phase];
    const auto level = [&](int bit) { return kIntensity[(left >> bit & 1) | (right >> bit & 1) << 1]; };
    const double value = new_card ? new_card_level(chroma, level(3), level(2), level(1), level(0)) : chroma + level(3);
    tables.samples[x] = static_cast<int>(value * contrast + brightness);
  }

  // The hue is set by yellow, which is the burst's.
  constexpr std::size_t kYellow = std::size_t{6} * 68;
  const double i = tables.samples[kYellow] - tables.samples[kYellow + 2];
  const double q = tables.samples[kYellow + 1] - tables.samples[kYellow + 3];
  constexpr double kTurn = 6.283185307179586;
  const double angle = kTurn * (33.0 + 90.0 + (mode.text_80 ? 14.0 : 4.0)) / 360.0;
  const double cosine = std::cos(angle);
  const double sine = std::sin(angle);
  const double length = std::sqrt(i * i + q * q);
  const double scale = length > 0 ? 256.0 * saturation / length : 0.0;
  const double adjust_i = -(i * cosine + q * sine) * scale;
  const double adjust_q = (q * cosine - i * sine) * scale;
  const auto matrix = [&](double from_i, double from_q, int& to_i, int& to_q) {
    to_i = static_cast<int>(from_i * adjust_i + from_q * adjust_q);
    to_q = static_cast<int>(-from_i * adjust_q + from_q * adjust_i);
  };
  matrix(0.9563, 0.6210, tables.red_i, tables.red_q);
  matrix(-0.2721, -0.6474, tables.green_i, tables.green_q);
  matrix(-1.1069, 1.7046, tables.blue_i, tables.blue_q);
  return tables;
}

void CompositeDecoder::decode_line(Mode mode, std::span<const std::uint8_t> dots, std::uint32_t* pixels) const {
  const Tables& tables = tables_[mode_index(mode)];
  const int width = static_cast<int>(std::min<std::size_t>(dots.size(), kLongestLine)) & ~3;
  // The signal, with black for five samples each side.
  constexpr int kMargin = 5;
  std::array<int, kLongestLine + 2 * kMargin + 2> signal{};
  const auto dot = [&](int x) -> std::size_t {
    return x >= 0 && x < width ? dots[static_cast<std::size_t>(x)] & 15U : 0U;
  };
  for (int x = -kMargin; x < width + kMargin; ++x) {
    signal[static_cast<std::size_t>(x + kMargin)] =
        tables.samples[dot(x) << 6 | dot(x + 1) << 2 | static_cast<std::size_t>(x & 3)];
  }
  const auto at = [&](int x) { return signal[static_cast<std::size_t>(x + kMargin)]; };
  // Four-tap filters pull out the two halves of the chroma; what is left is the luminance.
  const auto chroma_a = [&](int x) { return at(x - 4) - 2 * (at(x - 2) - at(x) + at(x + 2)) + at(x + 4); };
  const auto chroma_b = [&](int x) { return 2 * (at(x - 3) - at(x - 1) + at(x + 1) - at(x + 3)); };
  const auto luminance = [&](int x) { return mode.color_burst ? 8 * at(x) - chroma_a(x) : 8 * at(x); };
  int before = luminance(-1);
  int here = luminance(0);
  for (int x = 0; x < width; ++x) {
    const int after = luminance(x + 1);
    const int y = (2 * here + before + after) * 256;
    before = here;
    here = after;
    if (!mode.color_burst) {
      pixels[x] = 0xFF000000 | to_byte(y) * 0x010101;
      continue;
    }
    // The subcarrier turns a quarter with each dot.
    int i = chroma_a(x);
    int q = chroma_b(x);
    if ((x & 1) != 0) {
      const int turned = -q;
      q = i;
      i = turned;
    }
    if ((x & 2) != 0) {
      i = -i;
      q = -q;
    }
    pixels[x] = 0xFF000000 | to_byte(y + tables.red_i * i + tables.red_q * q) << 16 |
                to_byte(y + tables.green_i * i + tables.green_q * q) << 8 |
                to_byte(y + tables.blue_i * i + tables.blue_q * q);
  }
}

} // namespace vitrine::cores::ibmpc
