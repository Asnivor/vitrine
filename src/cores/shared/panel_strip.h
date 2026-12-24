// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// A front panel drawn as a strip of lamps and legends below a terminal's picture, whose dots are half as wide as high.
class PanelStrip {
public:
  static constexpr int kWidth = 720;
  static constexpr int kHeight = 66;
  static constexpr int kCharacterWidth = 8;
  static constexpr int kCharacterHeight = 10;

  // `font` is a character ROM of sixteen lines a character, for the legends; `out` in the rest is kWidth by kHeight
  // dots.
  explicit PanelStrip(std::vector<std::uint8_t> font) : font_(std::move(font)) {}

  static void clear(std::span<std::uint32_t> out);
  static void fill(int left, int top, int width, int height, std::uint32_t colour, std::span<std::uint32_t> out);
  // A red lamp between unlit and lit.
  [[nodiscard]] static std::uint32_t lamp_colour(double level);
  // A lamp with its legend above it.
  void lamp(int middle, int top, std::string_view legend, double level, std::span<std::uint32_t> out) const;
  void text(int left, int top, std::string_view legend, std::span<std::uint32_t> out) const;

private:
  std::vector<std::uint8_t> font_;
};

} // namespace vitrine::cores
