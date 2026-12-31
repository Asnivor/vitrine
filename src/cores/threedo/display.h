// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/misc/3do_madam.cpp, 3do_amy.cpp (the lines on which the list runs, how many
// words one entry can have), license BSD-3-Clause, copyright-holders Angelo Salese
//
// Written from 3DO's own descriptions, US 5,502,462 (the list) and US 5,481,275 (the interpolation).

#pragma once

#include "cores/threedo/memory.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::cores::threedo {

// The picture's way out: Madam follows a list in video RAM that says for each group of lines where they are and which
// colours they have, and Clio and Amy make 640 dots by 480 of 320 by 240. See docs/threedo.md.
class Display {
public:
  static constexpr int kPixels = 320;
  static constexpr int kLines = 240;
  static constexpr int kWidth = 2 * kPixels;
  static constexpr int kHeight = 2 * kLines;
  static constexpr int kFirstLine = 6; // of the field, for which the list is read
  static constexpr int kHidden = 16;   // lines before those that are shown

  Display();
  void reset();

  // The beginning of a field: the list's address, or `on` false for a dark screen.
  void begin_field(std::uint32_t list, bool on);
  // The next line: 16 hidden ones, then the 240.
  void draw_line(const Memory& memory);
  void end_field();
  void set_shown(bool shown) { shown_ = shown; }

  [[nodiscard]] const std::uint32_t* picture() const { return picture_.data(); }

  // How the four pixels round a dot are mixed, in quarters: the dot's own, the one beside it, the one above or below it
  // and the one across. `positions` has two bits for each in that order, from bit 6 down: the vertical and the
  // horizontal half of the pixel that its colour belongs to, as seen from the dot.
  using Weights = std::array<std::uint8_t, 4>;
  [[nodiscard]] static Weights weigh(unsigned positions);

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kBackground = 32; // the palette's last entry

  // How a group of pixels is shown: those with bit 15 set can have another.
  struct Mode {
    std::uint8_t vertical = 0; // where the sub-position comes from: 0, 1, or 2 for the pixel's own bit
    std::uint8_t horizontal = 0;
    std::uint8_t blue = 0; // its lowest bit: 0, 1 for bit 0, 2 for bit 5
    bool smooth_down = false;
    bool smooth_across = false;
  };
  // A pixel of a line that has been read.
  struct Dot {
    std::uint32_t colour = 0;  // 0xRRGGBB
    std::uint8_t position = 0; // bit 1 the lower half, bit 0 the right one
    std::uint8_t smooth = 0;   // kDown, kAcross
  };
  static constexpr std::uint8_t kDown = 2, kAcross = 1;
  using Line = std::array<Dot, kPixels>;

  void read_entry(const Memory& memory);
  void obey(std::uint32_t word);
  static void choose(Mode& mode, std::uint32_t vertical, std::uint32_t horizontal, std::uint32_t blue);
  void read_line(const Memory& memory, std::uint32_t address, const std::array<std::uint32_t, 33>& palette, Line& line);
  [[nodiscard]] std::uint32_t next_line(std::uint32_t address) const;
  // One row of dots, from the line that it belongs to and the one that it is nearer to.
  void draw_row(int row, const Line& own, const Line& other, bool lower);
  void darken_row(int row);

  std::uint32_t list_ = 0;
  bool running_ = false;
  bool shown_ = false;
  int line_ = 0;                // of the list
  std::int32_t lines_left_ = 0; // of the entry
  std::uint32_t next_entry_ = 0;
  std::uint32_t current_ = 0; // the addresses of the line and of the one before it. Bit 1: the lower of two in a word
  std::uint32_t previous_ = 0;
  std::int32_t width_ = kPixels; // from a pair of lines to the next, in words
  bool has_picture_ = false;
  bool follows_ = false; // the previous line is the last current one
  std::array<std::uint32_t, 33> palette_{};
  std::array<std::uint32_t, 33> previous_palette_{};
  Mode plain_;
  Mode window_;
  bool has_windows_ = false; // bit 15 chooses the second mode and the fixed palette
  bool has_background_ = false;
  bool swaps_ = false;
  bool repeats_ = false; // the fixed palette's low bits
  bool colours_only_ = false;
  bool skip_down_ = false; // for one line

  Line above_{};
  Line here_{};
  bool above_drawn_ = false;
  std::vector<std::uint32_t> picture_;
};

} // namespace vitrine::cores::threedo
