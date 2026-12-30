// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2019-2022 Fabrizio Di Vittorio, for the drawing algorithms
//
// Derived from: vdp-gl (the Agon's fork of FabGL 1.0.8) src/displaycontroller.{h,cpp}, src/fabutils.{h,cpp},
// src/dispdrivers/vgapalettedcontroller.cpp

#include "cores/agon/vdp_canvas.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

namespace vitrine::agon {

namespace {

struct Hsv {
  double h = 0;
  double s = 0;
  double v = 0;
};

Hsv hsv_of(Colour colour) {
  const double r = (colour >> 4 & 3) / 3.0;
  const double g = (colour >> 2 & 3) / 3.0;
  const double b = (colour & 3) / 3.0;
  const double most = std::max({r, g, b});
  const double least = std::min({r, g, b});
  const double range = most - least;
  Hsv hsv;
  if (most != least) {
    if (most == r) {
      hsv.h = std::fmod(60.0 * ((g - b) / range) + 360.0, 360.0);
    } else if (most == g) {
      hsv.h = std::fmod(60.0 * ((b - r) / range) + 120.0, 360.0);
    } else {
      hsv.h = std::fmod(60.0 * ((r - g) / range) + 240.0, 360.0);
    }
  }
  hsv.s = most == 0 ? 0 : range / most * 100.0;
  hsv.v = most * 100.0;
  return hsv;
}

int root_of(int value) {
  int root = static_cast<int>(std::sqrt(static_cast<double>(value)));
  while (root * root > value) {
    --root;
  }
  while ((root + 1) * (root + 1) <= value) {
    ++root;
  }
  return root;
}

int outcode(int x, int y, const Rect& clip) {
  int code = 0;
  if (x < clip.x1) {
    code = 1;
  } else if (x > clip.x2) {
    code = 2;
  }
  if (y < clip.y1) {
    code |= 4;
  } else if (y > clip.y2) {
    code |= 8;
  }
  return code;
}

// Whether any of the line is inside: it is still drawn from its true ends, so that its steps don't move.
bool line_crosses(int x1, int y1, int x2, int y2, const Rect& clip) {
  int first = outcode(x1, y1, clip);
  int second = outcode(x2, y2, clip);
  // Four sides, each cut at most once an end.
  for (int turn = 0; turn < 16; ++turn) {
    if (first == 0 && second == 0) {
      return true;
    }
    if ((first & second) != 0) {
      return false;
    }
    const int code = first != 0 ? first : second;
    int x = 0;
    int y = 0;
    if ((code & 8) != 0) {
      x = x1 + (x2 - x1) * (clip.y2 - y1) / (y2 - y1);
      y = clip.y2;
    } else if ((code & 4) != 0) {
      x = x1 + (x2 - x1) * (clip.y1 - y1) / (y2 - y1);
      y = clip.y1;
    } else if ((code & 2) != 0) {
      y = y1 + (y2 - y1) * (clip.x2 - x1) / (x2 - x1);
      x = clip.x2;
    } else {
      y = y1 + (y2 - y1) * (clip.x1 - x1) / (x2 - x1);
      x = clip.x1;
    }
    if (code == first) {
      x1 = x;
      y1 = y;
      first = outcode(x, y, clip);
    } else {
      x2 = x;
      y2 = y;
      second = outcode(x, y, clip);
    }
  }
  return false;
}

// 0 to 3, anticlockwise from the top right.
int quadrant_of(int x, int y) {
  if (x < 0) {
    return y > 0 ? 2 : 1;
  }
  return y <= 0 ? 0 : 3;
}

// A line walked a row at a time beside an arc.
struct Edge {
  int x1 = 0, y1 = 0, x2 = 0, y2 = 0;
  int centre_x = 0, centre_y = 0;
  int least = 0, most = 0; // of the row that is walked
  int x = 0, y = 0;
  int dx = 0, dy = 0;
  int abs_dx = 0, abs_dy = 0;
  int step_x = 1, step_y = 1;
  int start_error = 0, error = 0;
  int quadrant = 0;
  bool has_pixels = false;

  Edge(int from_x, int from_y, int to_x, int to_y, int cx, int cy)
      : x1(from_x), y1(from_y), x2(to_x), y2(to_y), centre_x(cx), centre_y(cy) {
    reset();
  }
  Edge(int from_x, int from_y, int to_x, int to_y) : Edge(from_x, from_y, to_x, to_y, from_x, from_y) {}

  void reset() {
    x = x1;
    y = y1;
    dx = x2 - x1;
    dy = y2 - y1;
    abs_dx = std::abs(dx);
    abs_dy = std::abs(dy);
    step_x = x1 < x2 ? 1 : -1;
    step_y = y1 <= y2 ? 1 : -1;
    start_error = abs_dx - abs_dy;
    error = start_error;
    quadrant = quadrant_of((x1 + x2) / 2 - centre_x, (y1 + y2) / 2 - centre_y);
    new_row(y1);
  }
  void new_row(int row) {
    least = x;
    most = x;
    has_pixels = row >= y1 && row <= y2;
  }
  void sort_by_y() {
    if (y1 > y2) {
      std::swap(x1, x2);
      std::swap(y1, y2);
    }
    reset();
  }
  [[nodiscard]] int length() const { return root_of(dx * dx + dy * dy); }

  // The same direction, as far as the radius.
  [[nodiscard]] Edge walked(int distance) const {
    const int target = distance * distance;
    int at_x = 0;
    int at_y = 0;
    int walk = start_error;
    if (abs_dx == 0 && abs_dy == 0) {
      return *this;
    }
    while (at_x * at_x + at_y * at_y < target) {
      const int twice = 2 * walk;
      if (twice >= -abs_dy) {
        walk -= abs_dy;
        at_x += step_x;
      }
      if (twice <= abs_dx) {
        walk += abs_dx;
        at_y += step_y;
      }
    }
    return {x1, y1, x1 + at_x, y1 + at_y, centre_x, centre_y};
  }

  void walk_to(int row) {
    if (step_y < 0 || !has_pixels || y > row) {
      return;
    }
    while (y <= row) {
      least = std::min(least, x);
      most = std::max(most, x);
      if (y == y2 && x == x2) {
        break;
      }
      const int twice = 2 * error;
      if (twice >= -abs_dy) {
        error -= abs_dy;
        x += step_x;
      }
      if (twice <= abs_dx) {
        error += abs_dx;
        ++y;
        if (y <= row) {
          least = x;
          most = x;
        }
      }
    }
  }
};

// What of an arc is in one quadrant.
struct Quadrant {
  bool has_start = false;
  bool has_end = false;
  bool whole = false;
  bool even = false;
  bool no_arc = false;
  bool nothing = false;
  bool start_flatter = false;

  Quadrant(int quadrant, const Edge& start, const Edge& end, int chord_quadrant = 9) {
    start_flatter = start.abs_dy * end.abs_dx < start.abs_dx * end.abs_dy;
    const int first = start.quadrant;
    has_start = first == quadrant;
    has_end = end.quadrant == quadrant;
    int last = end.quadrant < first ? end.quadrant + 4 : end.quadrant;
    if ((start_flatter != ((first & 1) == 0)) && first == last) {
      last += 4;
    }
    const bool has_chord = chord_quadrant == quadrant || has_start || has_end;
    if (quadrant < first) {
      quadrant += 4;
    }
    whole = quadrant > first && quadrant < last;
    even = (quadrant & 1) == 0;
    no_arc = quadrant < first || quadrant > last;
    nothing = no_arc && !has_chord;
  }

  [[nodiscard]] bool contains(const Edge& start, const Edge& end, int x, int y) const {
    if (whole) {
      return true;
    }
    if (no_arc) {
      return false;
    }
    const int ax = std::abs(x);
    const int ay = std::abs(y);
    const bool after_start = even ? start.abs_dy * ax <= start.abs_dx * ay : start.abs_dy * ax >= start.abs_dx * ay;
    const bool before_end = even ? end.abs_dy * ax >= end.abs_dx * ay : end.abs_dy * ax <= end.abs_dx * ay;
    if (has_start && has_end) {
      return start_flatter != even ? after_start || before_end : after_start && before_end;
    }
    return has_start ? after_start : has_end && before_end;
  }
};

int nearest_int(float value) { return static_cast<int>(value >= 0.0F ? value + 0.5F : value - 0.5F); }

// The four edges of one step of a sheared ellipse, a row above and a row below its middle.
struct ShearedStep {
  int upper_left = 0, upper_right = 0, lower_left = 0, lower_right = 0;
  int upper = 0, lower = 0;

  ShearedStep(Point centre, int half_width, int half_height, int shear, int dy) {
    const float inverse = 1.0F / static_cast<float>(half_height);
    const float part = static_cast<float>(dy) * inverse;
    const float rest = 1.0F - part * part;
    const float half = static_cast<float>(half_width) * std::sqrt(rest);
    const float offset = static_cast<float>(shear) * static_cast<float>(dy) * inverse;
    upper = centre.y - dy;
    lower = centre.y + dy;
    upper_left = centre.x + nearest_int(offset - half);
    upper_right = centre.x + nearest_int(offset + half);
    lower_left = centre.x + nearest_int(-offset - half);
    lower_right = centre.x + nearest_int(-offset + half);
  }
};

struct Transformed {
  float x = 0;
  float y = 0;
};

Transformed apply(const Matrix& m, float x, float y) {
  return {m[0] * x + m[1] * y + m[2], m[3] * x + m[4] * y + m[5]};
}

// Runs `each(x, y, offset)` over what of a width by height picture at (x, y) is inside the clip.
template <class F>
void over_visible(const Rect& clip, int x, int y, int width, int height, F&& each) {
  const int first_x = std::max(0, clip.x1 - x);
  const int first_y = std::max(0, clip.y1 - y);
  const int last_x = std::min(width - 1, clip.x2 - x);
  const int last_y = std::min(height - 1, clip.y2 - y);
  for (int from_y = first_y; from_y <= last_y; ++from_y) {
    for (int from_x = first_x; from_x <= last_x; ++from_x) {
      each(x + from_x, y + from_y, from_x, from_y);
    }
  }
}

// The colour of a picture's pixel, or -1 where it is clear.
int colour_at(const BitmapView& bitmap, int x, int y) {
  const auto width = static_cast<std::size_t>(bitmap.width);
  const std::size_t index = static_cast<std::size_t>(y) * width + static_cast<std::size_t>(x);
  switch (bitmap.format) {
  case BitmapFormat::Mask: {
    const std::size_t at = static_cast<std::size_t>(y) * ((width + 7) / 8) + static_cast<std::size_t>(x >> 3);
    return (bitmap.data[at] << (x & 7) & 0x80) != 0 ? bitmap.foreground : -1;
  }
  case BitmapFormat::Rgba2222: {
    // Red is at the bottom of the byte and opacity at the top.
    const std::uint8_t pixel = bitmap.data[index];
    return (pixel & 0xC0) != 0 ? (pixel & 3) << 4 | (pixel & 0x0C) | (pixel >> 4 & 3) : -1;
  }
  case BitmapFormat::Rgba8888: {
    const std::uint8_t* pixel = bitmap.data.data() + index * 4;
    return pixel[3] != 0 ? (pixel[0] >> 6) << 4 | (pixel[1] >> 6) << 2 | pixel[2] >> 6 : -1;
  }
  default:
    return -1;
  }
}

} // namespace

std::size_t BitmapView::bytes_needed() const {
  if (width <= 0 || height <= 0) {
    return 0;
  }
  const auto w = static_cast<std::size_t>(width);
  const auto h = static_cast<std::size_t>(height);
  switch (format) {
  case BitmapFormat::Mask:
    return (w + 7) / 8 * h;
  case BitmapFormat::Rgba8888:
    return w * h * 4;
  case BitmapFormat::Undefined:
    return 0;
  default:
    return w * h;
  }
}

void Canvas::PaintOptions::sync_state(emu::StateArchive& ar) {
  ar.sync("mode", mode);
  ar.sync("swap", swap);
  ar.sync("invert", invert);
}

void Canvas::set_mode(int width, int height, int colours, bool double_buffered) {
  width_ = width;
  height_ = height;
  colours_ = colours;
  double_buffered_ = double_buffered;
  shown_ = 0;
  const std::size_t size = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
  pixels_[0].assign(size, 0);
  pixels_[1].assign(double_buffered ? size : 0, 0);
  pen = 0x3F;
  brush = 0;
  paint = {};
  line = {};
  pen_width = 1;
  fill_glyphs = false;
  position_ = {};
  pattern_.fill(0xAA);
  pattern_offset_ = 0;
  pattern_length_ = 8;
  clip_ = {0, 0, width - 1, height - 1};
}

void Canvas::set_palette(int index, Colour colour) { palette_[static_cast<std::size_t>(index) & 15] = colour & 63; }

void Canvas::palette_changed() {
  std::array<Hsv, 16> entries;
  const auto count = static_cast<std::size_t>(std::min(colours_, 16));
  for (std::size_t i = 0; i < count; ++i) {
    entries[i] = hsv_of(palette_[i]);
  }
  for (std::size_t colour = 0; colour < nearest_.size(); ++colour) {
    const Hsv wanted = hsv_of(static_cast<Colour>(colour));
    int best = 1000000000;
    for (std::size_t i = 0; i < count; ++i) {
      const double h = wanted.h - entries[i].h;
      const double s = wanted.s - entries[i].s;
      const double v = wanted.v - entries[i].v;
      const int distance = static_cast<int>(h * h + s * s + v * v);
      // The highest of equals wins, but for an exact match, where the search ends.
      if (distance <= best) {
        nearest_[colour] = static_cast<std::uint8_t>(i);
        best = distance;
        if (best == 0) {
          break;
        }
      }
    }
  }
}

void Canvas::set_line_pattern_length(int length) {
  pattern_length_ = static_cast<std::uint8_t>(std::clamp(length, 1, 64));
}

void Canvas::set_clip(Rect rect) {
  clip_ = {std::clamp(rect.x1, 0, width_ - 1), std::clamp(rect.y1, 0, height_ - 1), std::clamp(rect.x2, 0, width_ - 1),
           std::clamp(rect.y2, 0, height_ - 1)};
}

Colour Canvas::pixel(int x, int y) const { return on_canvas(x, y) ? colour_of(row(y)[x]) : 0; }

void Canvas::put(std::uint8_t& pixel, std::uint8_t value, PaintMode mode) const {
  const auto mask = static_cast<std::uint8_t>(colours_ - 1);
  switch (mode) {
  case PaintMode::Set:
    pixel = value;
    break;
  case PaintMode::Or:
    pixel |= value;
    break;
  case PaintMode::And:
    pixel &= value;
    break;
  case PaintMode::Xor:
    pixel ^= value;
    break;
  case PaintMode::Invert:
    pixel ^= mask;
    break;
  case PaintMode::NoOp:
    break;
  case PaintMode::AndNot:
    pixel &= static_cast<std::uint8_t>(~value);
    break;
  case PaintMode::OrNot:
    pixel |= static_cast<std::uint8_t>(~value & mask);
    break;
  }
}

void Canvas::fill_span(int y, int x1, int x2, std::uint8_t value, PaintMode mode) {
  std::uint8_t* line_of = row(y);
  if (mode == PaintMode::Set) {
    std::fill(line_of + x1, line_of + x2 + 1, value);
    return;
  }
  for (int x = x1; x <= x2; ++x) {
    put(line_of[x], value, mode);
  }
}

void Canvas::clear() { std::fill(drawn().begin(), drawn().end(), pixel_for(actual_brush())); }

void Canvas::set_pixel(int x, int y) { plot(x, y, pixel_for(actual_pen())); }

void Canvas::line_to(int x, int y) {
  draw_line(position_.x, position_.y, x, y);
  position_ = {x, y};
}

void Canvas::draw_line(int x1, int y1, int x2, int y2) {
  if (pen_width > 1) {
    draw_thick_line(x1, y1, x2, y2);
    return;
  }
  const PaintMode mode = paint.invert ? PaintMode::Invert : paint.mode;
  const std::uint8_t value = pixel_for(actual_pen());
  if (!line.dotted && (y1 == y2 || x1 == x2)) {
    const bool level = y1 == y2;
    int from = level ? x1 : y1;
    int to = level ? x2 : y2;
    const int step = from < to ? 1 : -1;
    const int side = level ? y1 : x1;
    if (side < (level ? clip_.y1 : clip_.x1) || side > (level ? clip_.y2 : clip_.x2)) {
      return;
    }
    from += line.omit_first ? step : 0;
    // The library compares the moved start with the end here.
    to -= line.omit_last ? (from < to ? 1 : -1) : 0;
    if (from > to) {
      std::swap(from, to);
    }
    const int least = level ? clip_.x1 : clip_.y1;
    const int most = level ? clip_.x2 : clip_.y2;
    if (from > most || to < least) {
      return;
    }
    from = std::clamp(from, least, most);
    to = std::clamp(to, least, most);
    if (level) {
      fill_span(side, from, to, value, mode);
    } else {
      for (int y = from; y <= to; ++y) {
        put(row(y)[side], value, mode);
      }
    }
    return;
  }
  if (!line_crosses(x1, y1, x2, y2, clip_)) {
    return;
  }
  const int dx = std::abs(x2 - x1);
  const int dy = std::abs(y2 - y1);
  const int step_x = x1 < x2 ? 1 : -1;
  const int step_y = y1 < y2 ? 1 : -1;
  int error = (dx > dy ? dx : -dy) / 2;
  bool omitting = line.omit_first;
  bool draws = !omitting;
  while (true) {
    const bool ending = x1 == x2 && y1 == y2;
    if (line.dotted) {
      if (!omitting && !(ending && line.omit_last)) {
        draws = (pattern_[pattern_offset_ >> 3 & 7] << (pattern_offset_ & 7) & 0x80) != 0;
        pattern_offset_ = static_cast<std::uint8_t>((pattern_offset_ + 1) % pattern_length_);
      } else {
        draws = false;
      }
    }
    if (draws && clip_.contains(x1, y1)) {
      put(row(y1)[x1], value, mode);
    }
    omitting = false;
    if (ending) {
      break;
    }
    const int before = error;
    if (before > -dx) {
      error -= dy;
      x1 += step_x;
    }
    if (before < dy) {
      error += dx;
      y1 += step_y;
    }
  }
}

void Canvas::draw_thick_line(int x1, int y1, int x2, int y2) {
  // A rectangle about the line. A line of no length lies level, as atan2(0, 0) has it.
  const double dx = x2 - x1;
  const double dy = y2 - y1;
  const double length = std::sqrt(dx * dx + dy * dy);
  const double half = pen_width / 2.0;
  const int across_x = length == 0 ? 0 : static_cast<int>(std::lround(-half * dy / length));
  const int across_y =
      length == 0 ? static_cast<int>(std::lround(half)) : static_cast<int>(std::lround(half * dx / length));
  const std::array<Point, 4> corners{Point{x1 + across_x, y1 + across_y}, Point{x1 - across_x, y1 - across_y},
                                     Point{x2 - across_x, y2 - across_y}, Point{x2 + across_x, y2 + across_y}};
  fill_path(corners, pixel_for(actual_pen()));
}

void Canvas::fill_rectangle(Rect rect) {
  const int x1 = std::min(rect.x1, rect.x2);
  const int x2 = std::max(rect.x1, rect.x2);
  const int y1 = std::min(rect.y1, rect.y2);
  const int y2 = std::max(rect.y1, rect.y2);
  if (x1 > clip_.x2 || x2 < clip_.x1 || y1 > clip_.y2 || y2 < clip_.y1) {
    return;
  }
  const std::uint8_t value = pixel_for(actual_brush());
  for (int y = std::max(y1, clip_.y1); y <= std::min(y2, clip_.y2); ++y) {
    fill_span(y, std::max(x1, clip_.x1), std::min(x2, clip_.x2), value);
  }
}

namespace {

// The library's ellipse, a step at a time: `edge` is told each point of the outline, and `level` each row that is done.
struct EllipseWalk {
  int half_width;
  int half_height;
  int a2 = half_width * half_width;
  int b2 = half_height * half_height;
  int crit1 = -(a2 / 4 + half_width % 2 + b2);
  int crit2 = -(b2 / 4 + half_height % 2 + a2);
  int crit3 = -(b2 / 4 + half_height % 2);
  int x = 0;
  int y = half_height;
  int t = -a2 * y;
  int dxt = 0;
  int dyt = -2 * a2 * y;

  [[nodiscard]] bool going() const { return y >= 0 && x <= half_width; }
  [[nodiscard]] bool only_x() const { return t + b2 * x <= crit1 || t + a2 * y <= crit3; }
  [[nodiscard]] bool only_y() const { return t - a2 * y > crit2; }
  void step_x() {
    ++x;
    dxt += 2 * b2;
    t += dxt;
  }
  void step_y() {
    --y;
    dyt += 2 * a2;
    t += dyt;
  }
};

} // namespace

void Canvas::draw_ellipse(int width, int height) {
  const std::uint8_t value = pixel_for(actual_pen());
  EllipseWalk walk{width / 2, height / 2};
  while (walk.going()) {
    // All four, even where two of them are one: a pixel that is inverted twice comes back, as it does there.
    plot(position_.x - walk.x, position_.y - walk.y, value);
    plot(position_.x - walk.x, position_.y + walk.y, value);
    plot(position_.x + walk.x, position_.y - walk.y, value);
    plot(position_.x + walk.x, position_.y + walk.y, value);
    if (walk.only_x()) {
      walk.step_x();
    } else if (walk.only_y()) {
      walk.step_y();
    } else {
      walk.step_x();
      walk.step_y();
    }
  }
}

void Canvas::fill_ellipse(int width, int height) {
  fill_ellipse_at(position_, width, height, pixel_for(actual_brush()));
}

void Canvas::fill_ellipse_at(Point centre, int width, int height, std::uint8_t value) {
  const auto span = [&](int y, int x1, int x2) {
    if (y >= clip_.y1 && y <= clip_.y2 && x1 <= clip_.x2 && x2 >= clip_.x1) {
      fill_span(y, std::max(x1, clip_.x1), std::min(x2, clip_.x2), value);
    }
  };
  EllipseWalk walk{width / 2, height / 2};
  while (walk.going()) {
    if (walk.only_x()) {
      walk.step_x();
      continue;
    }
    span(centre.y - walk.y, centre.x - walk.x, centre.x + walk.x);
    if (walk.y != 0) {
      span(centre.y + walk.y, centre.x - walk.x, centre.x + walk.x);
    }
    if (!walk.only_y()) {
      walk.step_x();
    }
    walk.step_y();
  }
  if (height / 2 == 0 && centre.y >= clip_.y1 && centre.y <= clip_.y2) {
    const int half = width / 2;
    fill_span(centre.y, std::clamp(centre.x - half, clip_.x1, clip_.x2),
              std::clamp(centre.x + half + 1, clip_.x1, clip_.x2), value);
  }
}

void Canvas::draw_sheared_ellipse(int width, int height, int shear) {
  const std::uint8_t value = pixel_for(actual_pen());
  const int half_width = width / 2;
  const int half_height = height / 2;
  if (half_height == 0) {
    for (int x = position_.x - half_width; x <= position_.x + half_width; ++x) {
      plot(x, position_.y, value);
    }
    return;
  }
  // Two edges that are more than a pixel apart are joined along both rows.
  const auto join = [&](int xa, int ya, int xb, int yb, bool skip_first_side) {
    const int distance = std::abs(xb - xa);
    const int step = xb > xa ? 1 : -1;
    int x = xa;
    for (int i = 1; i < distance; ++i) {
      x += step;
      const bool first_side = i <= distance / 2;
      if (!(skip_first_side && first_side)) {
        plot(x, first_side ? ya : yb, value);
      }
    }
  };
  ShearedStep last(position_, half_width, half_height, shear, 0);
  for (int dy = 0; dy <= half_height; ++dy) {
    const ShearedStep now(position_, half_width, half_height, shear, dy);
    plot(now.upper_left, now.upper, value);
    if (now.upper_right != now.upper_left) {
      plot(now.upper_right, now.upper, value);
    }
    if (dy != 0) {
      plot(now.lower_left, now.lower, value);
      if (now.lower_right != now.lower_left) {
        plot(now.lower_right, now.lower, value);
      }
      const bool over_centre = last.lower == last.upper;
      join(last.upper_left, last.upper, now.upper_left, now.upper, false);
      join(last.upper_right, last.upper, now.upper_right, now.upper, false);
      join(last.lower_left, last.lower, now.lower_left, now.lower, over_centre);
      join(last.lower_right, last.lower, now.lower_right, now.lower, over_centre);
    }
    last = now;
  }
}

void Canvas::fill_sheared_ellipse(int width, int height, int shear) {
  const std::uint8_t value = pixel_for(actual_brush());
  const int half_width = width / 2;
  const int half_height = height / 2;
  const auto span = [&](int y, int x1, int x2) {
    x1 = std::max(x1, clip_.x1);
    x2 = std::min(x2, clip_.x2);
    if (y >= clip_.y1 && y <= clip_.y2 && x1 <= x2) {
      fill_span(y, x1, x2, value);
    }
  };
  if (half_height == 0) {
    span(position_.y, position_.x - half_width, position_.x + half_width);
    return;
  }
  const auto join = [&](int xa, int ya, int xb, int yb, bool right) {
    const int distance = std::abs(xb - xa);
    const int step = xb > xa ? 1 : -1;
    int x = xa;
    for (int i = 1; i < distance; ++i) {
      x += step;
      const bool first_side = i <= distance / 2;
      const int edge = first_side ? xa : xb;
      if (!(right ? x < edge : x > edge)) {
        span(first_side ? ya : yb, x, x);
      }
    }
  };
  ShearedStep last(position_, half_width, half_height, shear, 0);
  for (int dy = 0; dy <= half_height; ++dy) {
    const ShearedStep now(position_, half_width, half_height, shear, dy);
    span(now.upper, now.upper_left, now.upper_right);
    if (dy != 0) {
      span(now.lower, now.lower_left, now.lower_right);
      join(last.upper_left, last.upper, now.upper_left, now.upper, false);
      join(last.upper_right, last.upper, now.upper_right, now.upper, true);
      join(last.lower_left, last.lower, now.lower_left, now.lower, false);
      join(last.lower_right, last.lower, now.lower_right, now.lower, true);
    }
    last = now;
  }
}

void Canvas::draw_arc(Point from, Point to) {
  const std::uint8_t value = pixel_for(actual_pen());
  const Edge start(position_.x, position_.y, from.x, from.y);
  const Edge end(position_.x, position_.y, to.x, to.y);
  const std::array<Quadrant, 4> quadrants{Quadrant(0, start, end), Quadrant(1, start, end), Quadrant(2, start, end),
                                          Quadrant(3, start, end)};
  int r = start.length();
  int x = -r;
  int y = 0;
  int error = 2 - 2 * r;
  const auto draw = [&](std::size_t quadrant, int at_x, int at_y) {
    if (quadrants[quadrant].contains(start, end, at_x, at_y)) {
      plot(position_.x + at_x, position_.y + at_y, value);
    }
  };
  do {
    draw(0, y, x);
    draw(1, x, -y);
    draw(2, -y, -x);
    draw(3, -x, y);
    r = error;
    if (r <= y) {
      error += ++y * 2 + 1;
    }
    if (r > x || error > y) {
      error += ++x * 2 + 1;
    }
  } while (x < 0);
}

namespace {

constexpr int kNoLeast = 999999;
constexpr int kNoMost = -999999;

struct Extent {
  int least = kNoLeast;
  int most = kNoMost;

  void take(int x) {
    least = std::min(least, x);
    most = std::max(most, x);
  }
};

} // namespace

void Canvas::fill_segment(Point from, Point to) {
  const std::uint8_t value = pixel_for(actual_brush());
  const Edge start(position_.x, position_.y, from.x, from.y);
  const Edge end(position_.x, position_.y, to.x, to.y);
  const int radius = start.length();
  const Edge end_line = end.walked(radius);
  Edge chord(start.dx, start.dy, end_line.dx, end_line.dy, 0, 0);
  chord.sort_by_y();
  const int chord_quadrant = quadrant_of((start.dx + end_line.dx) / 2, (start.dy + end_line.dy) / 2);
  const std::array<Quadrant, 4> quadrants{
      Quadrant(0, start, end_line, chord_quadrant), Quadrant(1, start, end_line, chord_quadrant),
      Quadrant(2, start, end_line, chord_quadrant), Quadrant(3, start, end_line, chord_quadrant)};
  int r = radius;
  int x = 0;
  int y = -r;
  int error = 2 - 2 * r;
  Extent extent;
  chord.new_row(y);
  const auto finish_row = [&] {
    const int at = position_.y + y;
    if (extent.least <= extent.most && at >= clip_.y1 && at <= clip_.y2) {
      const int x1 = position_.x + (chord.has_pixels ? std::min(extent.least, chord.least) : extent.least);
      const int x2 = position_.x + (chord.has_pixels ? std::max(extent.most, chord.most) : extent.most);
      if (x1 <= clip_.x2 && x2 >= clip_.x1) {
        fill_span(at, std::max(x1, clip_.x1), std::min(x2, clip_.x2), value);
      }
    }
    error += ++y * 2 + 1;
    extent = {};
    chord.new_row(y);
  };
  const auto take = [&](std::size_t quadrant, int at_x, int at_y) {
    if (quadrants[quadrant].contains(start, end, at_x, at_y)) {
      extent.take(at_x);
    }
  };
  if (quadrants[0].nothing && quadrants[1].nothing) {
    y = 0;
  } else {
    do {
      take(0, x, y);
      take(1, -x, y);
      chord.walk_to(y);
      r = error;
      if (r <= x) {
        ++x;
        error += x * 2 + 1;
      }
      if (r > y || error > x) {
        finish_row();
      }
    } while (y < 0);
  }
  if (quadrants[2].nothing && quadrants[3].nothing) {
    return;
  }
  r = radius;
  x = -radius;
  y = 0;
  error = 2 - 2 * r;
  do {
    take(2, x, y);
    take(3, -x, y);
    chord.walk_to(y);
    r = error;
    if (r <= y) {
      finish_row();
    }
    if (r > x || error > y) {
      error += ++x * 2 + 1;
    }
  } while (x < 0);
  finish_row();
}

void Canvas::fill_sector(Point from, Point to) {
  const std::uint8_t value = pixel_for(actual_brush());
  const Edge start(position_.x, position_.y, from.x, from.y);
  const Edge end(position_.x, position_.y, to.x, to.y);
  const int radius = start.length();
  const std::array<Quadrant, 4> quadrants{Quadrant(0, start, end), Quadrant(1, start, end), Quadrant(2, start, end),
                                          Quadrant(3, start, end)};
  Edge start_line(0, 0, start.dx, start.dy);
  const Edge end_walked = end.walked(radius);
  Edge end_line(0, 0, end_walked.dx, end_walked.dy);
  const bool start_leftmost = start_line.dx < end_line.dx;
  start_line.sort_by_y();
  end_line.sort_by_y();
  int r = radius;
  int x = 0;
  int y = -r;
  int error = 2 - 2 * r;
  Extent left;
  Extent right;
  start_line.new_row(y);
  end_line.new_row(y);
  bool shown_left = false;
  bool shown_right = false;
  bool shown_start = false;
  bool shown_end = false;

  const auto span = [&](int at, int x1, int x2) {
    if (x1 <= clip_.x2 && x2 >= clip_.x1) {
      // The ends can be the wrong way round, and the library then draws nothing.
      const int from_x = std::clamp(x1, clip_.x1, clip_.x2);
      const int to_x = std::clamp(x2, clip_.x1, clip_.x2);
      if (from_x <= to_x) {
        fill_span(at, from_x, to_x, value);
      }
    }
  };
  const auto finish_row = [&](bool upper) {
    const int at = position_.y + y;
    const bool has_left = left.least <= 0;
    const bool has_right = right.most >= 0;
    if (at >= clip_.y1 && at <= clip_.y2 && (has_left || has_right || start_line.has_pixels || end_line.has_pixels)) {
      std::array<int, 6> ends{};
      std::size_t count = 0;
      const auto add = [&](int end_x) { ends[count++] = end_x; };
      if (has_left) {
        add(left.least);
      }
      bool has_start = start_line.has_pixels;
      bool has_end = end_line.has_pixels;
      shown_left = shown_left || has_left;
      shown_right = shown_right || has_right;
      if (upper) {
        if (has_start && !shown_start) {
          has_start = start_line.x < 0 ? has_left : has_right;
        }
        if (has_end && !shown_end) {
          has_end = end_line.x < 0 ? has_left : has_right;
        }
      } else {
        if (shown_left && !has_left) {
          if (has_end && end_line.x < 0 && (!has_right || !start_leftmost)) {
            has_end = false;
          }
          if (has_start && start_line.x < 0 && (!has_right || start_leftmost)) {
            has_start = false;
          }
        }
        if (shown_right && !has_right) {
          if (has_end && start_leftmost && end_line.x > 0) {
            has_end = false;
          }
          if (has_start && !start_leftmost && start_line.x > 0) {
            has_start = false;
          }
        }
      }
      shown_start = shown_start || has_start;
      shown_end = shown_end || has_end;
      if (has_start && has_end) {
        const Edge& first = start_leftmost ? start_line : end_line;
        const Edge& second = start_leftmost ? end_line : start_line;
        if (has_left && has_right && start_leftmost == upper) {
          add(first.most);
          add(std::min(second.least, right.least));
          add(right.most);
        } else {
          if (!has_left) {
            add(first.least);
          }
          add(has_right ? right.most : second.most);
        }
      } else if (has_start || has_end) {
        const Edge& only = has_start ? start_line : end_line;
        if (!has_left) {
          add(only.least);
        }
        add(has_right ? right.most : only.most);
      } else if (has_right) {
        if (!has_left) {
          add(right.least);
        }
        add(right.most);
      }
      if (count % 2 == 1) {
        add(has_left ? left.most : ends[count - 1]);
      }
      if (count == 4 && ends[1] == ends[2]) {
        span(at, position_.x + ends[0], position_.x + ends[3]);
      } else {
        if (count >= 2) {
          span(at, position_.x + ends[0], position_.x + ends[1]);
        }
        if (count == 4) {
          span(at, position_.x + ends[2], position_.x + ends[3]);
        }
      }
    }
    error += ++y * 2 + 1;
    left = {};
    right = {};
    start_line.new_row(y);
    end_line.new_row(y);
  };
  const auto take = [&](std::size_t quadrant, Extent& extent, int at_x, int at_y) {
    if (quadrants[quadrant].contains(start, end, at_x, at_y)) {
      extent.take(at_x);
    }
  };
  if (quadrants[0].nothing && quadrants[1].nothing) {
    y = 0;
    start_line.new_row(y);
    end_line.new_row(y);
  } else {
    do {
      take(0, right, x, y);
      take(1, left, -x, y);
      start_line.walk_to(y);
      end_line.walk_to(y);
      r = error;
      if (r <= x) {
        ++x;
        error += x * 2 + 1;
      }
      if (r > y || error > x) {
        finish_row(true);
      }
    } while (y < 0);
  }
  shown_left = false;
  shown_right = false;
  if (quadrants[2].nothing && quadrants[3].nothing) {
    finish_row(true);
    return;
  }
  r = radius;
  x = -radius;
  y = 0;
  error = 2 - 2 * r;
  do {
    take(2, left, x, y);
    take(3, right, -x, y);
    start_line.walk_to(y);
    end_line.walk_to(y);
    r = error;
    if (r <= y) {
      finish_row(false);
    }
    if (r > x || error > y) {
      error += ++x * 2 + 1;
    }
  } while (x < 0);
  finish_row(false);
}

void Canvas::fill_path(std::span<const Point> points) { fill_path(points, pixel_for(actual_brush())); }

void Canvas::fill_path(std::span<const Point> points, std::uint8_t value) {
  if (points.empty()) {
    return;
  }
  const int least_x = clip_.x1;
  const int most_x = clip_.x2 + 1;
  int least_y = points[0].y;
  int most_y = 0;
  for (const Point& point : points) {
    least_y = std::min(least_y, point.y);
    most_y = std::max(most_y, point.y);
  }
  std::vector<int> nodes;
  nodes.reserve(points.size());
  for (int y = std::max(clip_.y1, least_y); y <= std::min(clip_.y2, most_y); ++y) {
    nodes.clear();
    std::size_t j = points.size() - 1;
    for (std::size_t i = 0; i < points.size(); ++i) {
      const Point& a = points[i];
      const Point& b = points[j];
      if ((a.y < y && b.y >= y) || (b.y < y && a.y >= y)) {
        const int over = (y - a.y) * (b.x - a.x);
        const int height = b.y - a.y;
        const bool rounds = ((over < 0) != (height > 0)) && over % height != 0;
        nodes.push_back(a.x + over / height + (rounds ? 1 : 0));
      }
      j = i;
    }
    std::sort(nodes.begin(), nodes.end());
    for (std::size_t i = 0; i + 1 < nodes.size(); i += 2) {
      if (nodes[i] >= most_x) {
        break;
      }
      if (nodes[i + 1] > least_x) {
        const int from = std::max(nodes[i], least_x);
        const int to = std::min(nodes[i + 1], most_x) - 1;
        if (from <= to) {
          fill_span(y, from, to, value);
        }
      }
    }
  }
}

void Canvas::fill_row(Colour match, bool scan_left, bool to_match) {
  const int y = position_.y;
  if (y < clip_.y1 || y > clip_.y2) {
    return;
  }
  const int start = std::clamp(position_.x, clip_.x1, clip_.x2);
  const std::uint8_t wanted = pixel_for(match);
  const std::uint8_t* pixels = row(y);
  const auto fills = [&](int x) { return (pixels[x] == wanted) != to_match; };
  int x2 = start;
  while (x2 <= clip_.x2 && fills(x2)) {
    ++x2;
  }
  --x2;
  int x1 = start;
  if (scan_left) {
    --x1;
    while (x1 >= clip_.x1 && fills(x1)) {
      --x1;
    }
    ++x1;
  }
  if (x1 < x2) {
    fill_span(y, x1, x2, pixel_for(actual_pen()));
    position_.x = x2;
  } else {
    position_.x = scan_left ? x2 + 1 : x2;
  }
}

void Canvas::flood_fill(Colour match, bool to_match) {
  if (!clip_.contains(position_.x, position_.y) || paint.mode == PaintMode::NoOp) {
    return;
  }
  const std::uint8_t wanted = pixel_for(match);
  const std::uint8_t value = pixel_for(actual_pen());
  const auto fills = [&](const std::uint8_t* pixels, int x) { return (pixels[x] == wanted) != to_match; };
  const std::uint8_t* seed = row(position_.y);
  if (!fills(seed, position_.x)) {
    return;
  }
  int first = position_.x;
  while (first > clip_.x1 && fills(seed, first - 1)) {
    --first;
  }
  int last = position_.x;
  while (last < clip_.x2 && fills(seed, last + 1)) {
    ++last;
  }
  fill_span(position_.y, first, last, value);
  struct Span {
    int x1;
    int x2;
    int y;
    int dy;
    bool left_ends; // it doesn't grow past that end
    bool right_ends;
  };
  std::vector<Span> spans;
  spans.push_back({first, last, position_.y + 1, 1, false, false});
  spans.push_back({first, last, position_.y - 1, -1, false, false});
  // A fill that leaves its own colour to be filled again would never end.
  const int limit = (clip_.x2 - clip_.x1 + 1) * (clip_.y2 - clip_.y1 + 1) + 1;
  for (int turn = 0; turn < limit && !spans.empty(); ++turn) {
    const Span span = spans.back();
    spans.pop_back();
    if (span.y < clip_.y1 || span.y > clip_.y2) {
      continue;
    }
    const std::uint8_t* pixels = row(span.y);
    const int leftmost = span.left_ends ? span.x1 : clip_.x1;
    const int rightmost = span.right_ends ? span.x2 : clip_.x2;
    int begin = span.x1;
    if (span.x1 >= clip_.x1 && span.x1 <= clip_.x2 && fills(pixels, span.x1)) {
      while (begin > leftmost && fills(pixels, begin - 1)) {
        --begin;
      }
    }
    int cursor = span.x1;
    bool is_first = true;
    while (cursor <= span.x2) {
      while (cursor <= rightmost && fills(pixels, cursor)) {
        ++cursor;
      }
      if (cursor > begin) {
        const int finish = cursor - 1;
        fill_span(span.y, begin, finish, value);
        spans.push_back({begin, finish, span.y + span.dy, span.dy, false, false});
        if (finish > span.x2) {
          spans.push_back({span.x2 + 1, finish, span.y - span.dy, -span.dy, true, false});
        }
        if (is_first && begin < span.x1) {
          spans.push_back({begin, span.x1 - 1, span.y - span.dy, -span.dy, false, true});
        }
      }
      ++cursor;
      while (cursor <= span.x2 && !fills(pixels, cursor)) {
        ++cursor;
      }
      begin = cursor;
      is_first = false;
    }
  }
}

void Canvas::draw_glyph(int x, int y, int width, int height, std::span<const std::uint8_t> glyph) {
  const std::size_t pitch = static_cast<std::size_t>(width + 7) / 8;
  if (glyph.size() < pitch * static_cast<std::size_t>(height)) {
    return;
  }
  const std::uint8_t ink = pixel_for(actual_pen());
  const std::uint8_t paper = pixel_for(actual_brush());
  over_visible(clip_, x, y, width, height, [&](int to_x, int to_y, int from_x, int from_y) {
    const std::uint8_t bits = glyph[static_cast<std::size_t>(from_y) * pitch + static_cast<std::size_t>(from_x >> 3)];
    if ((bits << (from_x & 7) & 0x80) != 0) {
      put(row(to_y)[to_x], ink, paint.mode);
    } else if (fill_glyphs) {
      put(row(to_y)[to_x], paper, paint.mode);
    }
  });
}

void Canvas::copy_rectangle(Rect from, int x, int y) {
  const int width = from.x2 - from.x1 + 1;
  const int height = from.y2 - from.y1 + 1;
  const int dx = x - from.x1;
  const int dy = y - from.y1;
  // From the side that it moves towards, so that it may lie over itself.
  for (int i = 0; i < height; ++i) {
    const int to_y = dy < 0 ? y + i : y + height - 1 - i;
    const int from_y = to_y - dy;
    if (to_y < clip_.y1 || to_y > clip_.y2 || from_y < 0 || from_y >= height_) {
      continue;
    }
    std::uint8_t* to_row = row(to_y);
    const std::uint8_t* from_row = row(from_y);
    for (int j = 0; j < width; ++j) {
      const int to_x = dx < 0 ? x + j : x + width - 1 - j;
      const int from_x = to_x - dx;
      if (to_x >= clip_.x1 && to_x <= clip_.x2 && from_x >= 0 && from_x < width_) {
        to_row[to_x] = from_row[from_x];
      }
    }
  }
}

void Canvas::scroll(Rect region, int dx, int dy) {
  region = {std::clamp(region.x1, 0, width_ - 1), std::clamp(region.y1, 0, height_ - 1),
            std::clamp(region.x2, 0, width_ - 1), std::clamp(region.y2, 0, height_ - 1)};
  const std::uint8_t value = pixel_for(actual_brush());
  const int columns = region.x2 - region.x1 + 1;
  const int rows = region.y2 - region.y1 + 1;
  if (columns <= 0 || rows <= 0) {
    return;
  }
  dy = std::clamp(dy, -rows, rows);
  dx = std::clamp(dx, -columns, columns);
  if (dy != 0) {
    for (int i = 0; i < rows - std::abs(dy); ++i) {
      const int to = dy < 0 ? region.y1 + i : region.y2 - i;
      const std::uint8_t* from = row(to - dy) + region.x1;
      std::copy(from, from + columns, row(to) + region.x1);
    }
    for (int i = 0; i < std::abs(dy); ++i) {
      fill_span(dy < 0 ? region.y2 - i : region.y1 + i, region.x1, region.x2, value, PaintMode::Set);
    }
  }
  if (dx != 0) {
    for (int y = region.y1; y <= region.y2; ++y) {
      std::uint8_t* first = row(y) + region.x1;
      std::uint8_t* end = first + columns;
      if (dx < 0) {
        std::copy(first - dx, end, first);
        std::fill(end + dx, end, value);
      } else {
        std::copy_backward(first, end - dx, end);
        std::fill(first, first + dx, value);
      }
    }
  }
}

void Canvas::draw_bitmap(int x, int y, const BitmapView& bitmap) {
  if (bitmap.data.size() < bitmap.bytes_needed() || bitmap.bytes_needed() == 0) {
    return;
  }
  const std::uint8_t swapped = pixel_for(pen);
  over_visible(clip_, x, y, bitmap.width, bitmap.height, [&](int to_x, int to_y, int from_x, int from_y) {
    if (bitmap.format == BitmapFormat::Native) {
      row(to_y)[to_x] = bitmap.data[static_cast<std::size_t>(from_y * bitmap.width + from_x)];
    } else if (const int colour = colour_at(bitmap, from_x, from_y); colour >= 0) {
      put(row(to_y)[to_x], paint.swap ? swapped : pixel_for(static_cast<Colour>(colour)), paint.mode);
    }
  });
}

void Canvas::draw_bitmap_on(std::span<std::uint8_t> target, int x, int y, const BitmapView& bitmap,
                            PaintOptions how) const {
  if (bitmap.data.size() < bitmap.bytes_needed() || bitmap.bytes_needed() == 0 ||
      target.size() < static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_)) {
    return;
  }
  const Rect whole{0, 0, width_ - 1, height_ - 1};
  over_visible(whole, x, y, bitmap.width, bitmap.height, [&](int to_x, int to_y, int from_x, int from_y) {
    std::uint8_t& pixel =
        target[static_cast<std::size_t>(to_y) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(to_x)];
    if (bitmap.format == BitmapFormat::Native) {
      pixel = bitmap.data[static_cast<std::size_t>(from_y * bitmap.width + from_x)];
    } else if (const int colour = colour_at(bitmap, from_x, from_y); colour >= 0) {
      put(pixel, pixel_for(static_cast<Colour>(colour)), how.mode);
    }
  });
}

void Canvas::draw_bitmap(int x, int y, const BitmapView& bitmap, const Matrix& matrix, const Matrix& inverse) {
  if (bitmap.data.size() < bitmap.bytes_needed() || bitmap.bytes_needed() == 0 ||
      bitmap.format == BitmapFormat::Native) {
    return;
  }
  const auto width = static_cast<float>(bitmap.width);
  const auto height = static_cast<float>(bitmap.height);
  // The box about the four corners, kept within what an int holds.
  constexpr float kFar = 32767.0F;
  float least_x = kFar;
  float least_y = kFar;
  float most_x = -kFar;
  float most_y = -kFar;
  for (const auto& [corner_x, corner_y] :
       {std::pair{0.0F, 0.0F}, std::pair{width, 0.0F}, std::pair{0.0F, height}, std::pair{width, height}}) {
    const Transformed at = apply(matrix, corner_x, corner_y);
    if (!std::isfinite(at.x) || !std::isfinite(at.y)) {
      return;
    }
    least_x = std::min(least_x, at.x);
    least_y = std::min(least_y, at.y);
    most_x = std::max(most_x, at.x);
    most_y = std::max(most_y, at.y);
  }
  const int x1 = std::max(static_cast<int>(least_x) + x, clip_.x1) - x;
  const int y1 = std::max(static_cast<int>(least_y) + y, clip_.y1) - y;
  const int x2 = std::min(static_cast<int>(most_x) + x, clip_.x2) - x;
  const int y2 = std::min(static_cast<int>(most_y) + y, clip_.y2) - y;
  const std::uint8_t swapped = pixel_for(pen);
  // The library leaves the box's last column and row out.
  for (int at_y = y1; at_y < y2; ++at_y) {
    for (int at_x = x1; at_x < x2; ++at_x) {
      const Transformed from = apply(inverse, static_cast<float>(at_x), static_cast<float>(at_y));
      if (!(from.x >= 0.0F && from.x < width && from.y >= 0.0F && from.y < height)) {
        continue;
      }
      if (const int colour = colour_at(bitmap, static_cast<int>(from.x), static_cast<int>(from.y)); colour >= 0) {
        put(row(at_y + y)[at_x + x], paint.swap ? swapped : pixel_for(static_cast<Colour>(colour)), paint.mode);
      }
    }
  }
}

void Canvas::copy_to_bitmap(int x, int y, int width, int height, std::vector<std::uint8_t>& rgba2222) const {
  rgba2222.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), 0);
  const Rect whole{0, 0, clip_.x2, clip_.y2};
  over_visible(whole, x, y, width, height, [&](int from_x, int from_y, int to_x, int to_y) {
    const Colour colour = colour_of(row(from_y)[from_x]);
    rgba2222[static_cast<std::size_t>(to_y * width + to_x)] =
        static_cast<std::uint8_t>(0xC0 | (colour & 3) << 4 | (colour & 0x0C) | colour >> 4);
  });
}

void Canvas::sync_state(emu::StateArchive& ar) {
  ar.sync("width", width_);
  ar.sync("height", height_);
  ar.sync("colours", colours_);
  ar.sync("double_buffered", double_buffered_);
  ar.sync("shown", shown_);
  ar.sync_vector("pixels0", pixels_[0]);
  ar.sync_vector("pixels1", pixels_[1]);
  ar.sync_array("palette", std::span(palette_));
  ar.sync_array("nearest", std::span(nearest_));
  ar.sync("clip_x1", clip_.x1);
  ar.sync("clip_y1", clip_.y1);
  ar.sync("clip_x2", clip_.x2);
  ar.sync("clip_y2", clip_.y2);
  ar.sync("x", position_.x);
  ar.sync("y", position_.y);
  ar.sync_array("pattern", std::span(pattern_));
  ar.sync("pattern_offset", pattern_offset_);
  ar.sync("pattern_length", pattern_length_);
  ar.sync("pen", pen);
  ar.sync("brush", brush);
  paint.sync_state(ar);
  ar.sync("dotted", line.dotted);
  ar.sync("omit_first", line.omit_first);
  ar.sync("omit_last", line.omit_last);
  ar.sync("pen_width", pen_width);
  ar.sync("fill_glyphs", fill_glyphs);
}

} // namespace vitrine::agon
