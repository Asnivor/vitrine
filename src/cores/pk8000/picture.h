// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::pk8000 {

// The picture, made of discrete logic from one of the four 16K pages of the RAM. Its modes are much like a TMS9918's:
//
//   0  40 x 24 characters 6 dots wide, in two colours, 64 bytes to a row
//   1  32 x 24 characters, a colour pair for each eight of the 256
//   2  32 x 24 places for the 256 characters of each third, with a pair for each of a character's lines
//   3  nothing but the border
//
// A dot is half a CPU state, a line 320 dots and a frame 308 lines. The machine reports its writes with the state of
// the frame in which their instruction began. How long after that they show, and which wait for the next line, was
// measured by Emu80's author (Pk8000.cpp, GPL-3.0-or-later, Viktor Pykhonin).
class Picture {
public:
  static constexpr int kDotsPerState = 2;
  static constexpr int kLineDots = 320;
  static constexpr int kLines = 308;
  static constexpr int kLineStates = kLineDots / kDotsPerState;
  static constexpr int kFrameStates = kLineStates * kLines;
  // What a television shows of it: 52 us of a line, and the lines with a picture or a border.
  static constexpr int kWidth = 260;
  static constexpr int kHeight = 280;

  explicit Picture(std::span<const std::uint8_t, 0x10000> ram);

  void reset();
  void begin_frame() { drawn_ = 0; }
  // Draws what is due by this state of the frame.
  void run_to(int state) { draw_to(state * kDotsPerState); }

  // ---- registers ----
  void write_mode(std::uint8_t value, int state);    // port &84
  void write_enable(bool on, int state);             // port &86, bit 4
  void write_colours(std::uint8_t value, int state); // port &88
  void write_text_base(std::uint8_t value, int state);
  void write_glyph_base(std::uint8_t value, int state);
  void write_pattern_base(std::uint8_t value, int state);
  void write_colour_base(std::uint8_t value, int state);
  void write_group_colours(int group, std::uint8_t value, int state); // ports &A0-&BF
  [[nodiscard]] std::uint8_t group_colours(int group) const { return groups_[static_cast<std::size_t>(group)]; }

  // Modes 0 and 3, whose lines have wide borders.
  [[nodiscard]] bool wide_borders() const { return mode_ == 0 || mode_ == 3; }
  // The state of a line at which its border ends.
  [[nodiscard]] int border_states() const { return wide_borders() ? 40 : 32; }

  void set_monochrome(bool on);
  [[nodiscard]] const std::uint32_t* pixels() const { return pixels_.data(); }

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] int shows_at(int state) const;
  void draw_to(int dot);
  void draw(int line, int from, int to);
  void draw_cells(int line, int from, int to, std::uint32_t* out) const;
  [[nodiscard]] std::uint8_t read(int address) const;

  std::span<const std::uint8_t, 0x10000> ram_;
  std::array<std::uint32_t, 16> palette_{};
  std::array<std::uint32_t, static_cast<std::size_t>(kWidth) * kHeight> pixels_{};
  int drawn_ = 0; // dots of this frame

  int mode_ = 0;
  int page_ = 0;
  int next_page_ = 0; // from the next line
  int glyphs_ = 0;
  int next_glyphs_ = 0;
  int text_ = 0;
  int patterns_ = 0;
  int colours_ = 0;
  std::uint8_t pair_ = 0; // ink in the low half, paper and border in the high one
  bool enabled_ = false;
  std::array<std::uint8_t, 32> groups_{};
};

} // namespace vitrine::cores::pk8000
