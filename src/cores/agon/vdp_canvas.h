// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2019-2022 Fabrizio Di Vittorio, for the drawing algorithms
//
// Derived from: vdp-gl (the Agon's fork of FabGL 1.0.8) src/displaycontroller.{h,cpp}, src/fabutils.{h,cpp}

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::agon {

// The video chip has two wires for each primary: a colour is 00RRGGBB, the order of the firmware's own table.
using Colour = std::uint8_t;

struct Point {
  int x = 0;
  int y = 0;
};

struct Rect {
  int x1 = 0;
  int y1 = 0;
  int x2 = 0;
  int y2 = 0;

  [[nodiscard]] bool contains(int x, int y) const { return x >= x1 && x <= x2 && y >= y1 && y <= y2; }
};

// The numbers are those of the firmware's plot modes.
enum class PaintMode : std::uint8_t { Set, Or, And, Xor, Invert, NoOp, AndNot, OrNot };

enum class BitmapFormat : std::uint8_t { Undefined, Native, Mask, Rgba2222, Rgba8888 };

// A picture somewhere in the video processor's memory.
struct BitmapView {
  int width = 0;
  int height = 0;
  BitmapFormat format = BitmapFormat::Undefined;
  Colour foreground = 0x3F; // of a mask
  std::span<const std::uint8_t> data;

  [[nodiscard]] std::size_t bytes_needed() const;
};

// Row-major, with the last row 0 0 1.
using Matrix = std::array<float, 9>;

// The picture that the video processor draws, by its drawing library's algorithms, so that every pixel falls where it
// does there. Sprites, the text cursor and the mouse pointer aren't in it: the frame takes them in when it is shown.
class Canvas {
public:
  void set_mode(int width, int height, int colours, bool double_buffered);

  [[nodiscard]] int width() const { return width_; }
  [[nodiscard]] int height() const { return height_; }
  [[nodiscard]] int colours() const { return colours_; }
  [[nodiscard]] bool double_buffered() const { return double_buffered_; }

  // What is on the screen, and what is drawn into: the same unless there are two buffers. A pixel is an index into the
  // palette, or in 64 colours the colour itself.
  [[nodiscard]] std::span<const std::uint8_t> shown() const { return pixels_[shown_]; }
  void swap_buffers() {
    if (double_buffered_) {
      shown_ ^= 1;
    }
  }

  void set_palette(int index, Colour colour);
  void palette_changed(); // after one or more
  [[nodiscard]] Colour colour_of(std::uint8_t pixel) const { return colours_ == 64 ? pixel : palette_[pixel & 15]; }
  [[nodiscard]] std::uint8_t pixel_for(Colour colour) const {
    return colours_ == 64 ? colour & 63 : nearest_[colour & 63];
  }

  struct PaintOptions {
    PaintMode mode = PaintMode::Set;
    bool swap = false;   // the pen's and the brush's colours change places
    bool invert = false; // straight lines only

    void sync_state(emu::StateArchive& ar);
  };
  struct LineOptions {
    bool dotted = false;
    bool omit_first = false;
    bool omit_last = false;
  };

  Colour pen = 0x3F;
  Colour brush = 0;
  PaintOptions paint;
  LineOptions line;
  int pen_width = 1;
  bool fill_glyphs = false;

  void set_line_pattern(std::span<const std::uint8_t, 8> pattern) {
    std::copy(pattern.begin(), pattern.end(), pattern_.begin());
  }
  void set_line_pattern_length(int length);
  void set_line_pattern_offset(int offset) { pattern_offset_ = static_cast<std::uint8_t>(offset % pattern_length_); }

  void set_clip(Rect rect);
  [[nodiscard]] Rect clip() const { return clip_; }

  [[nodiscard]] Colour pixel(int x, int y) const; // 0 outside the picture
  [[nodiscard]] bool on_canvas(int x, int y) const { return x >= 0 && x < width_ && y >= 0 && y < height_; }

  void clear();
  void move_to(int x, int y) { position_ = {x, y}; }
  [[nodiscard]] Point position() const { return position_; }
  void set_pixel(int x, int y);
  void line_to(int x, int y);
  void fill_rectangle(Rect rect);
  void draw_ellipse(int width, int height); // about the position, as all of the round ones are
  void fill_ellipse(int width, int height);
  void draw_sheared_ellipse(int width, int height, int shear);
  void fill_sheared_ellipse(int width, int height, int shear);
  void draw_arc(Point from, Point to);
  void fill_segment(Point from, Point to);
  void fill_sector(Point from, Point to);
  void fill_path(std::span<const Point> points);
  void fill_row(Colour match, bool scan_left, bool to_match);
  void flood_fill(Colour match, bool to_match);
  void draw_glyph(int x, int y, int width, int height, std::span<const std::uint8_t> glyph);
  void copy_rectangle(Rect from, int x, int y);
  void scroll(Rect region, int dx, int dy);
  void draw_bitmap(int x, int y, const BitmapView& bitmap);
  void draw_bitmap(int x, int y, const BitmapView& bitmap, const Matrix& matrix, const Matrix& inverse);
  void copy_to_bitmap(int x, int y, int width, int height, std::vector<std::uint8_t>& rgba2222) const;

  // Draws into someone else's picture of the canvas' size, as the sprites do on the frame that is shown.
  void draw_bitmap_on(std::span<std::uint8_t> target, int x, int y, const BitmapView& bitmap, PaintOptions how) const;

  void sync_state(emu::StateArchive& ar);

private:
  [[nodiscard]] std::vector<std::uint8_t>& drawn() { return pixels_[double_buffered_ ? shown_ ^ 1 : 0]; }
  [[nodiscard]] const std::vector<std::uint8_t>& drawn() const { return pixels_[double_buffered_ ? shown_ ^ 1 : 0]; }
  [[nodiscard]] std::uint8_t* row(int y) {
    return drawn().data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(width_);
  }
  [[nodiscard]] const std::uint8_t* row(int y) const {
    return drawn().data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(width_);
  }
  [[nodiscard]] Colour actual_pen() const { return paint.swap ? brush : pen; }
  [[nodiscard]] Colour actual_brush() const { return paint.swap ? pen : brush; }

  void put(std::uint8_t& pixel, std::uint8_t value, PaintMode mode) const;
  void plot(int x, int y, std::uint8_t value) {
    if (clip_.contains(x, y)) {
      put(row(y)[x], value, paint.mode);
    }
  }
  void fill_span(int y, int x1, int x2, std::uint8_t value) { fill_span(y, x1, x2, value, paint.mode); }
  void fill_span(int y, int x1, int x2, std::uint8_t value, PaintMode mode);
  void draw_line(int x1, int y1, int x2, int y2);
  void draw_thick_line(int x1, int y1, int x2, int y2);
  void fill_path(std::span<const Point> points, std::uint8_t value);
  void fill_ellipse_at(Point centre, int width, int height, std::uint8_t value);

  int width_ = 0;
  int height_ = 0;
  int colours_ = 16;
  bool double_buffered_ = false;
  std::uint8_t shown_ = 0;
  std::array<std::vector<std::uint8_t>, 2> pixels_;
  std::array<Colour, 16> palette_{};
  std::array<std::uint8_t, 64> nearest_{}; // which of the palette stands for each colour
  Rect clip_;
  Point position_;
  std::array<std::uint8_t, 8> pattern_{0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA};
  std::uint8_t pattern_offset_ = 0;
  std::uint8_t pattern_length_ = 8;
};

} // namespace vitrine::agon
