// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/handhelds/panel.h"

#include <string>
#include <utility>
#include <vector>

// Short ways to write the tables of lights and buttons that make up a game. Boxes are given by their top left corner.
namespace vitrine::cores::handhelds {

inline constexpr Colour kRedLight{255, 52, 34};
inline constexpr Colour kBlack{14, 14, 16};
inline constexpr Colour kWhite{236, 234, 226};

[[nodiscard]] inline Light disc(int grid, int segment, double x, double y, double diameter,
                                const Colour& colour = kRedLight) {
  Light light;
  light.grid = grid;
  light.segment = segment;
  light.at = {x, y};
  light.width = diameter;
  light.colour = colour;
  return light;
}

[[nodiscard]] inline Light bar(int grid, int segment, double x, double y, double width, double height,
                               const Colour& colour = kRedLight) {
  Light light = disc(grid, segment, x + width / 2, y + height / 2, width, colour);
  light.shape = Light::Shape::Box;
  light.height = height;
  return light;
}

// A place that can be pressed, which the case or a light shows.
[[nodiscard]] inline Button bare(std::string control, std::string host, int line, int bits, double x, double y,
                                 double width, double height) {
  Button button;
  button.control = std::move(control);
  button.host = std::move(host);
  button.line = line;
  button.bits = bits;
  button.look = Button::Look::Bare;
  button.x = x;
  button.y = y;
  button.width = width;
  button.height = height;
  return button;
}

[[nodiscard]] inline Button key(std::string control, std::string host, int line, int bits, double x, double y,
                                double width, double height, std::string label, const Colour& cap = kWhite,
                                const Colour& ink = kBlack) {
  Button button = bare(std::move(control), std::move(host), line, bits, x, y, width, height);
  button.look = Button::Look::Square;
  button.label = std::move(label);
  button.cap = cap;
  button.ink = ink;
  return button;
}

[[nodiscard]] inline Button round_key(std::string control, std::string host, int line, int bits, double x, double y,
                                      double diameter, std::string label, const Colour& cap = kWhite,
                                      const Colour& ink = kBlack) {
  Button button =
      key(std::move(control), std::move(host), line, bits, x, y, diameter, diameter, std::move(label), cap, ink);
  button.look = Button::Look::Round;
  return button;
}

[[nodiscard]] inline Switch slide(std::string control, std::string host, std::string name,
                                  std::vector<Switch::Position> positions, double x, double y, double width,
                                  double height, const Colour& ink = kWhite) {
  Switch item;
  item.control = std::move(control);
  item.host = std::move(host);
  item.name = std::move(name);
  item.positions = std::move(positions);
  item.x = x;
  item.y = y;
  item.width = width;
  item.height = height;
  item.ink = ink;
  return item;
}

} // namespace vitrine::cores::handhelds
