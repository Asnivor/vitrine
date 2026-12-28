// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::devices {

struct SvgPoint {
  double x = 0;
  double y = 0;
};

// One filled area of a drawing: closed outlines of straight lines, in the drawing's order from back to front.
struct SvgShape {
  std::string title; // of the element, or of the nearest group round it that has one
  std::array<std::uint8_t, 3> colour{};
  std::uint8_t alpha = 255;
  bool even_odd = false; // how outlines within outlines make holes; else by their direction
  std::vector<std::vector<SvgPoint>> outlines;
};

// Reads the shapes of an SVG drawing and scales it to `width` by `height`. It knows what drawings of liquid crystal
// displays are made of: paths, basic shapes, groups, transforms, fills and strokes in plain colours. It doesn't know
// gradients, text, images, clipping or `use`. Throws std::runtime_error for what isn't an SVG.
[[nodiscard]] std::vector<SvgShape> read_svg(std::string_view text, double width, double height);

} // namespace vitrine::devices
