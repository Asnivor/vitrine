// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace vitrine::cores::boards {

struct Point {
  double x = 0;
  double y = 0;
};

struct Colour {
  double r = 0;
  double g = 0;
  double b = 0;
};

[[nodiscard]] Colour mix(const Colour& a, const Colour& b, double amount);
[[nodiscard]] std::uint32_t pack(const Colour& colour);
[[nodiscard]] Colour unpack(std::uint32_t pixel);
// The distance from a point to a line, and to a rounded box's edge (negative inside it).
[[nodiscard]] double line_distance(Point point, Point from, Point to);
[[nodiscard]] double box_distance(Point point, Point centre, double half_width, double half_height, double radius);

// A picture to draw a circuit board on: shapes with smooth edges, lettering made of strokes, and the parts that a
// board carries. Boxes are given by their top left corner.
class Drawing {
public:
  Drawing(int width, int height, const Colour& colour);

  [[nodiscard]] int width() const { return width_; }
  [[nodiscard]] int height() const { return height_; }
  [[nodiscard]] const std::vector<std::uint32_t>& pixels() const { return pixels_; }

  // Paints wherever `distance` of a point is under 0, inside a box.
  template <class Distance, class Paint>
  void fill(Point top_left, Point bottom_right, Distance&& distance, Paint&& paint) {
    const int x0 = std::max(0, static_cast<int>(std::floor(top_left.x)) - 1);
    const int y0 = std::max(0, static_cast<int>(std::floor(top_left.y)) - 1);
    const int x1 = std::min(width_, static_cast<int>(std::ceil(bottom_right.x)) + 1);
    const int y1 = std::min(height_, static_cast<int>(std::ceil(bottom_right.y)) + 1);
    for (int y = y0; y < y1; ++y) {
      for (int x = x0; x < x1; ++x) {
        const Point point{x + 0.5, y + 0.5};
        const double cover = std::clamp(0.5 - distance(point), 0.0, 1.0);
        if (cover > 0) {
          auto& pixel =
              pixels_[static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(x)];
          pixel = pack(mix(unpack(pixel), paint(point), cover));
        }
      }
    }
  }

  void box(double x, double y, double width, double height, double radius, const Colour& colour);
  // The same, from one colour at the top to another at the bottom.
  void shaded_box(double x, double y, double width, double height, double radius, const Colour& top,
                  const Colour& bottom);
  void disc(Point centre, double radius, const Colour& colour);
  void line(Point from, Point to, double width, const Colour& colour);
  // Capitals, digits and signs, `height` high; other characters are left as spaces. '~' is an arrow to the right,
  // '`' one to the left and '^' one upwards.
  void text(std::string_view text, Point centre, double height, const Colour& colour, double weight = 0.13);
  [[nodiscard]] static double text_width(std::string_view text, double height);
  struct Stroke {
    Point from;
    Point to;
  };
  // The strokes that such a text is made of.
  [[nodiscard]] static std::vector<Stroke> text_strokes(std::string_view text, Point centre, double height);

  // An integrated circuit lying along x (or, if it is higher than wide, along y), with its pins and its name.
  void chip(double x, double y, double width, double height, int pins_a_side, std::string_view name);
  // A resistor lying along x.
  void resistor(double x, double y, double length);
  void capacitor(Point centre, double radius);
  // A hole for a screw, in its ring of solder.
  void hole(Point centre, double radius);
  // An edge connector's fingers from `x` on, at the bottom of the board.
  void fingers(double x, double y, int count, double pitch, double length);
  // Conductors that run together, with a bend in the middle.
  void tracks(Point from, Point to, int count, double pitch, const Colour& colour);

private:
  int width_;
  int height_;
  std::vector<std::uint32_t> pixels_;
};

} // namespace vitrine::cores::boards
