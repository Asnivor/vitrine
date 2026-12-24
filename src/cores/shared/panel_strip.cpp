// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/panel_strip.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace vitrine::cores {

void PanelStrip::clear(std::span<std::uint32_t> out) {
  constexpr std::uint32_t kBoard = 0xFF101418u;
  std::ranges::fill(out, kBoard);
}

void PanelStrip::fill(int left, int top, int width, int height, std::uint32_t colour, std::span<std::uint32_t> out) {
  for (int line = top; line < top + height; ++line) {
    std::fill_n(out.begin() + static_cast<std::ptrdiff_t>(line) * kWidth + left, width, colour);
  }
}

std::uint32_t PanelStrip::lamp_colour(double level) {
  constexpr std::array<double, 3> kUnlit = {52, 12, 10};
  constexpr std::array<double, 3> kLit = {255, 60, 40};
  std::uint32_t colour = 0xFF;
  for (std::size_t part = 0; part < kLit.size(); ++part) {
    const double value = kUnlit[part] + (kLit[part] - kUnlit[part]) * level;
    colour = colour << 8 | static_cast<std::uint32_t>(std::lround(value));
  }
  return colour;
}

void PanelStrip::lamp(int middle, int top, std::string_view legend, double level, std::span<std::uint32_t> out) const {
  constexpr int kLampWidth = 10;
  constexpr int kLampHeight = 5;
  text(middle - static_cast<int>(legend.size()) * kCharacterWidth / 2, top, legend, out);
  fill(middle - kLampWidth / 2, top + kCharacterHeight, kLampWidth, kLampHeight, lamp_colour(level), out);
}

void PanelStrip::text(int left, int top, std::string_view legend, std::span<std::uint32_t> out) const {
  constexpr std::uint32_t kInk = 0xFFB8BCC0u;
  constexpr std::size_t kFontLines = 16;
  for (std::size_t index = 0; index < legend.size(); ++index) {
    const std::size_t shape = static_cast<std::size_t>(legend[index]) * kFontLines;
    for (int line = 0; line < kCharacterHeight; ++line) {
      const int dots = font_[shape + static_cast<std::size_t>(line)];
      for (int dot = 0; dot < kCharacterWidth; ++dot) {
        if (((dots >> (kCharacterWidth - 1 - dot)) & 1) != 0) {
          fill(left + static_cast<int>(index) * kCharacterWidth + dot, top + line, 1, 1, kInk, out);
        }
      }
    }
  }
}

} // namespace vitrine::cores
