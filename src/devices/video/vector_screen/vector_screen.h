// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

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

  void clear();
  // `colour` says how much of the light goes to red, green and blue, 256 being all.
  void draw(std::span<const BeamStroke> strokes, const std::array<int, 3>& colour, int percent);
  // Turns the light into a picture of `width` by `height` pixels.
  void develop(std::uint32_t* pixels, std::ptrdiff_t pitch) const;

  [[nodiscard]] int width() const { return width_; }
  [[nodiscard]] int height() const { return height_; }

private:
  [[nodiscard]] std::int64_t deviation() const;
  void draw(const BeamStroke& stroke, const std::array<int, 3>& colour, int percent);
  void add(int x, int y, std::int64_t light, const std::array<int, 3>& colour);

  int half_width_;
  int half_height_;
  int width_ = 0;
  int height_ = 0;
  int brightness_ = 100;
  std::vector<std::uint8_t> steps_;  // each distance, in parts of a pixel, in the steps of the spot's profile
  std::vector<std::uint32_t> light_; // three to a pixel, in 256ths
};

} // namespace vitrine::devices
