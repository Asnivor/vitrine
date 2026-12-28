// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) Curt Coder
// Derived from: MAME @ db241df3f0 src/mame/luxor/abc80_v.cpp, abc80.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::abc80 {

// The ABC 80's picture: 24 rows of 40 characters or of 2x3 blocks, drawn by counters, four PROMs and an SN74S263
// character generator from 1K of memory. The TKN80 card's picture has 80 columns and 2K.
//
// It is drawn a character cell at a time up to the beam (run_to), before the memory changes and at each frame's end.
class Video {
public:
  static constexpr int kLines = 313;
  static constexpr int kCells = 64; // in a line; the 80-column picture has twice as many
  static constexpr int kCellDots = 6;
  static constexpr int kLeftDots = 30; // before the visible part of a line
  static constexpr int kTopLines = 15;
  static constexpr int kWidth = kCells * kCellDots - kLeftDots;
  static constexpr int kHeight = kLines - kTopLines;

  static constexpr std::size_t kHorizontalProm = 256;
  static constexpr std::size_t kVerticalProm = 512;
  static constexpr std::size_t kLineProm = 512;
  static constexpr std::size_t kAttributeProm = 256;
  static constexpr std::size_t kCharacterRom = 2560; // 128 characters of 10 rows, in the first half

  struct Roms {
    std::vector<std::uint8_t> horizontal;
    std::vector<std::uint8_t> vertical;
    std::vector<std::uint8_t> line;
    std::vector<std::uint8_t> attribute;
    std::vector<std::uint8_t> characters;
  };

  // `memory` is the picture's own, 1K, or 2K with the 80-column card.
  Video(Roms roms, std::span<const std::uint8_t> memory);

  void power_on();
  void begin_frame();
  // Draws every cell the beam has passed at `line` and `position`, in sixty-fourths of the line.
  void run_to(int line, int position);
  void set_wide(bool wide) { wide_ = wide; }
  [[nodiscard]] bool wide() const { return wide_; }
  void set_colour(std::uint32_t colour) { colour_ = colour; }

  [[nodiscard]] const std::uint32_t* pixels() const { return pixels_.data(); }
  [[nodiscard]] int width() const { return width_; }

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] std::size_t address() const;
  void draw_cell(int cell, bool data_row);
  void put_cell(int cell, std::uint8_t dots);

  Roms roms_;
  std::span<const std::uint8_t> memory_;
  bool card_; // the 80-column card is fitted
  int width_;
  std::vector<std::uint32_t> pixels_;
  std::uint32_t colour_ = 0xFFFFFFFFU;

  bool wide_ = false;
  int line_ = 0; // the next cell to draw
  int cell_ = 0;
  int column_ = 0; // the counters
  int row_ = 0;
  std::uint8_t latch_ = 0;
  bool graphics_ = false;
  int blink_ = 0; // frames
};

} // namespace vitrine::cores::abc80
