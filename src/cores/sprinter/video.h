// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Andrei I. Holub
// Derived from: MAME @ db241df3f0 src/mame/sinclair/sprinter.cpp (the picture's squares, palettes and interrupts)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"
#include "emu/types.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::cores::sprinter {

// The Sprinter's picture: 256K of video RAM as 256 lines of 1024 bytes, and for every square of 16 by 8 dots four bytes
// in that same memory which say what is there: dots in 256 or 16 colours, two characters, a Spectrum's border, or
// nothing. Squares marked as the last kind also make the interrupt: it comes where a row of them ends.
//
// Columns &300 to &39F of a line hold the squares' bytes (a pair of lines for each column of squares, two screens), and
// &3E0 to &3FF the eight palettes, a line for each colour.
//
// The game configuration of the logic, which Thunder in the Deep loads, has squares that scroll by themselves instead.
//
// Time is in clocks of 42 MHz from the start of the frame, three to a dot. Before anything that the picture depends on
// changes, the machine calls run_until().
class Video {
public:
  static constexpr std::size_t kMemorySize = 0x40000;
  static constexpr int kDotClocks = 3;
  static constexpr int kLineDots = 896;
  static constexpr int kLineClocks = kLineDots * kDotClocks;
  static constexpr int kLongLines = 320;
  static constexpr int kShortLines = 312; // a Spectrum's
  static constexpr int kBorderLeft = 48;
  static constexpr int kBorderTop = 16;
  static constexpr int kPictureDots = 640;
  static constexpr int kPictureLines = 256;
  static constexpr int kWidth = kBorderLeft + kPictureDots + kBorderLeft;
  static constexpr int kHeight = kBorderTop + kPictureLines + kBorderTop;
  static constexpr int kNoInterrupt = -1;

  Video();

  void power_on();
  void begin_frame(std::uint64_t frame, bool draw);
  void run_until(int clocks);
  void end_frame() { run_until(lines_ * kLineClocks); }

  void write(std::uint32_t address, std::uint8_t value);
  [[nodiscard]] std::vector<std::uint8_t>& memory() { return memory_; }

  void set_lines(int lines);
  [[nodiscard]] int lines() const { return lines_; }
  [[nodiscard]] int frame_clocks() const { return lines_ * kLineClocks; }
  void set_game_configuration(bool on);
  void set_border(std::uint8_t colour) { border_ = colour & 7; }
  void set_screen(std::uint8_t value);           // RGMOD: bit 0 is which of the two sets of squares
  void set_second_characters(bool on) { second_characters_ = on; } // the Spectrum's second screen
  void set_position(std::uint8_t value);         // the picture's place: dots in the low half, lines in the high

  // False once something has changed where the interrupts are, until next_interrupt() is asked again.
  [[nodiscard]] bool interrupts_known() const { return interrupts_known_; }
  // The first interrupt of this frame after a moment in it, or kNoInterrupt.
  [[nodiscard]] int next_interrupt(int clocks);

  [[nodiscard]] emu::VideoView view() const { return {pixels_.data(), kWidth, kHeight, kWidth, 384, 288}; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kSquareDots = 16;
  static constexpr int kSquareLines = 8;
  static constexpr int kColumns = kLineDots / kSquareDots;
  static constexpr int kRows = kLongLines / kSquareLines;
  static constexpr std::uint32_t kStride = 1024;
  static constexpr std::uint32_t kNoSquare = 0xFFFFFFFF;

  // Where a square's four bytes are.
  [[nodiscard]] std::uint32_t square(int column, int row) const {
    return static_cast<std::uint32_t>(1 + column * 2 + (screen_ & 1) * 0x80) * kStride +
           static_cast<std::uint32_t>(0x300 + row * 4);
  }
  [[nodiscard]] std::uint8_t byte(std::uint32_t address) const { return memory_[address & (kMemorySize - 1)]; }
  void draw_line(int line, int from, int to);
  void draw_dots(std::uint32_t mode, int line_in_square, int first, int count, std::uint32_t* out) const;
  void draw_characters(std::uint32_t mode, int line_in_square, int first, int count, std::uint32_t* out) const;
  void draw_game_line(int line, int from, int to);
  void set_colour(std::uint32_t address);
  void find_interrupts();

  std::vector<std::uint8_t> memory_;
  std::vector<std::uint32_t> pixels_;
  std::array<std::uint32_t, 2048> colours_{}; // eight palettes of 256
  int lines_ = kLongLines;
  std::uint8_t border_ = 0;
  std::uint8_t screen_ = 0;
  bool second_characters_ = false;
  int shift_x_ = 0;
  int shift_y_ = 0;
  bool game_ = false;

  // Within a frame.
  bool flash_ = false;
  bool draw_ = true;
  int drawn_ = 0; // dots of the frame that have been
  int scroll_x_ = 0;
  int scroll_y_ = 0;
  std::uint32_t game_square_ = kNoSquare;

  bool interrupts_known_ = false;
  std::size_t interrupt_count_ = 0;
  std::array<int, static_cast<std::size_t>(kColumns * kRows)> interrupts_{}; // in their order
};

} // namespace vitrine::cores::sprinter
