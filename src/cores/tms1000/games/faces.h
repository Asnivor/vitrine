// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/handhelds/shapes.h"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

// Cases and displays as tables. A table counts in units of its own, and says where in the picture they lie.
namespace vitrine::cores::tms1000 {

// Something printed on a case. Boxes are given by their top left corner; a disc or lettering fills its box.
struct Print {
  enum class Shape { Box, Disc, Text };
  Shape shape = Shape::Box;
  double x = 0;
  double y = 0;
  double width = 0;
  double height = 0;
  handhelds::Colour colour;
  std::string_view text{};
};

// Something that lights up, between a grid and a segment.
struct Lamp {
  enum class Shape {
    Disc,
    Box,
    Digit,         // seven segments, from `segment` on
    DigitAndPoint, // and an eighth
    Word,
    Card,   // a word that can't be seen until it is lit
    Rising, // a stroke from corner to corner
    Falling,
    Saucer,
    Rocket,
    Bunker,
    Gun,
    Heart, // the four suits of cards
    Spade,
    Diamond,
    Club,
  };
  int grid = 0;
  int segment = 0;
  Shape shape = Shape::Disc;
  double x = 0;
  double y = 0;
  double width = 0;
  double height = 0;
  std::string_view text{};
};

struct Scale {
  double size = 1; // of a unit, in pixels
  double left = 0; // where the units' origin lies
  double top = 0;
};

struct Title {
  std::string_view text;
  handhelds::Point centre;
  double height = 20;
};

struct Face {
  handhelds::Colour body;
  Title title;
  Scale scale;
  std::span<const Print> prints;
};

void draw_face(handhelds::Drawing& surface, const Face& face);
void draw_prints(handhelds::Drawing& surface, std::span<const Print> prints, const Scale& scale);
void add_lamps(std::vector<handhelds::Light>& lights, std::span<const Lamp> lamps, const Scale& scale,
               const handhelds::Colour& colour = handhelds::kRedLight,
               const handhelds::Colour& digits = handhelds::kRedLight);

} // namespace vitrine::cores::tms1000
