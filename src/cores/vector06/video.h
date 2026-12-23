// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::vector06 {

// The picture: 256 lines of 512 dots (or 256 of twice the width) in a border, from four planes of 8K, through sixteen
// palette registers. It is drawn as the beam goes, so that a program may change any of it in the middle of a line.
//
// A position is a dot of the 12 MHz clock since the start of the raster's first line.
class Video {
public:
  static constexpr int kLineDots = 768;
  static constexpr int kLines = 312;
  static constexpr int kFrameDots = kLineDots * kLines;
  static constexpr int kPictureDots = 512;
  static constexpr int kPictureLines = 256;
  static constexpr int kSideBorder = 56; // 52 us of a line, as a television shows
  static constexpr int kWidth = kPictureDots + 2 * kSideBorder;
  static constexpr int kHeight = 288;
  static constexpr std::size_t kPlanesSize = 0x8000;

  // `planes` is the upper half of the memory.
  explicit Video(std::span<const std::uint8_t, kPlanesSize> planes);

  void power_on();
  // The beam at a frame's start.
  void begin_frame(int dot) { dot_ = dot; }
  void draw_until(int dot);

  void set_border(int dot, std::uint8_t colour);
  // 512 dots across, each with two of the four planes, for 256 with all four.
  void set_wide(int dot, bool wide);
  // The line of the planes at the picture's top. Read once a frame, just before the first line.
  void set_scroll(int dot, std::uint8_t line);
  // A palette register is chosen by the colour the beam is drawing.
  void write_palette(int dot, std::uint8_t value);

  [[nodiscard]] const std::uint32_t* pixels() const { return framebuffer_.data(); }

  void sync_state(emu::StateArchive& archive);

private:
  void draw_border(int end);
  void draw_cell(int end);
  void load_cell(int line, int column);
  [[nodiscard]] std::size_t border_colour(int x) const;
  [[nodiscard]] std::size_t cell_colour(int dot) const;
  [[nodiscard]] std::size_t colour_at(int dot);

  std::span<const std::uint8_t, kPlanesSize> planes_;
  std::vector<std::uint32_t> framebuffer_;
  std::array<std::uint8_t, 16> palette_{};
  std::array<std::uint32_t, 16> colours_{};
  std::array<std::uint8_t, 4> cell_{}; // the planes' bytes of the eight pixels being drawn
  int dot_ = 0;                        // the next to draw
  std::uint8_t border_ = 0;
  std::uint8_t scroll_port_ = 0;
  std::uint8_t scroll_ = 0; // the port as this frame has it
  bool wide_ = false;
};

} // namespace vitrine::cores::vector06
