// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/vector_screen/light_filter.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// What a beam did between two moments at which its course or its strength changed: a line, or a spot if it stood still.
struct BeamStroke {
  std::int32_t x0 = 0; // in the machine's units, with 0 in the middle of the tube
  std::int32_t y0 = 0; // and up positive
  std::int32_t x1 = 0;
  std::int32_t y1 = 0;
  std::int32_t light = 0; // the beam's strength times how long it took
};

// The face of a tube whose beam goes where the machine sends it. The light of a stroke is spread over its length, so
// that a slow line is brighter than a fast one, and over a round spot's profile. Where strokes meet, their light adds
// up. All in whole numbers, so that a picture is the same everywhere.
class VectorScreen {
public:
  static constexpr int kBaseWidth = 360; // the width, in dots, at which the light of a line is given

  // The tube's half width and height in the machine's units.
  VectorScreen(int half_width, int half_height) : half_width_(half_width), half_height_(half_height) {}

  void set_size(int width, int height);
  // Per cent; 100 is as the machine has it.
  void set_brightness(int percent) { brightness_ = percent; }
  // How much of a glow there is round what is bright, in per cent; none at the start.
  void set_glow(int percent) { glow_ = percent; }

  void clear();
  // `colour` says how much of the light goes to red, green and blue, 256 being all.
  void draw(std::span<const BeamStroke> strokes, const std::array<int, 3>& colour, int percent);
  // Turns the light into a picture of `width` by `height` pixels, seen through a sheet of as many dots if there is one.
  // The sheet takes its part before the light is brought down to what a picture can show, so that the brightest lines
  // come through it nearly white.
  void develop(std::uint32_t* pixels, std::ptrdiff_t pitch, std::span<const LightFilter> sheet = {});

  [[nodiscard]] int width() const { return width_; }
  [[nodiscard]] int height() const { return height_; }

private:
  [[nodiscard]] std::int64_t deviation() const;
  void draw(const BeamStroke& stroke, const std::array<int, 3>& colour, int percent);
  void spread_glow();
  template <bool kSheet>
  void develop_rows(std::uint32_t* pixels, std::ptrdiff_t pitch, std::span<const LightFilter> sheet) const;
  void add(int x, int y, std::int64_t light, const std::array<int, 3>& colour);

  int half_width_;
  int half_height_;
  int width_ = 0;
  int height_ = 0;
  int brightness_ = 100;
  int glow_ = 0;
  bool coloured_ = false;            // some of the light isn't white
  std::vector<std::uint8_t> steps_;  // each distance, in parts of a pixel, in the steps of the spot's profile
  std::vector<std::uint32_t> light_; // three to a pixel, in 256ths
  // The glow, on a grid of wider cells: one number to a cell, or three where the light has colours
  int cell_ = 1;
  int cells_across_ = 0;
  int cells_down_ = 0;
  std::vector<std::uint32_t> glow_light_, close_, wide_, scratch_;
  std::vector<std::uint32_t> sums_;
  mutable std::vector<std::uint32_t> line_; // the glow along a row
  std::vector<std::uint16_t> cell_at_,
      cell_part_; // for each column of the picture: the cell before it, and how far past
};

} // namespace vitrine::devices
