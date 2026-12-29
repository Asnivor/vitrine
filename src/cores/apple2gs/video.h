// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) R. Belmont
// Derived from: MAME @ db241df3f0 src/mame/apple/apple2video.cpp, apple2video.h, apple2gs.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/apple2gs/timing.h"
#include "emu/state_archive.h"
#include "emu/types.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::apple2gs {

// The video switches, as the Mega II and the VGC hold them.
struct VideoSwitches {
  bool text = true, mixed = false, page2 = false, hires = false;
  bool store80 = false, columns80 = false, alternate_set = false;
  bool double_res = false;          // annunciator 3 low
  std::uint8_t text_colours = 0xF2; // foreground and background
  std::uint8_t border = 2;
  std::uint8_t new_video = 0x01; // bit 7 Super Hi-Res, 6 its linear addressing, 5 monochrome double hi-res
  std::uint8_t language = 0;     // bit 3 the alternate character set, 5-7 which; bit 4 50 Hz

  [[nodiscard]] bool super() const { return (new_video & 0x80) != 0; }
  void sync_state(emu::StateArchive& archive);
};

// The Mega II's and the VGC's picture: the scanner reads slow RAM as the beam moves, so the machine calls run_to()
// before it changes that RAM or a switch.
class Video {
public:
  static constexpr int kSideCells = 6; // the border shown on each side, in Mega II cycles
  static constexpr int kCells = kColumns + kSideCells * 2;
  static constexpr int kCellWidth = 32; // two pixels for each of Super Hi-Res's 640
  static constexpr int kWidth = kCells * kCellWidth;
  static constexpr int kHeight = 240;

  // `memory` is the 128 KB of slow RAM, `characters` the Mega II's character ROM (2 KB for each set it holds).
  Video(std::span<const std::uint8_t> memory, std::span<const std::uint8_t> characters);

  VideoSwitches switches;

  void power_on();
  // Fetches everything before cycle `cycle` of line `line` (which may be past the line's end).
  void run_to(int line, int cycle);
  // At the end of a frame of `lines` lines.
  void end_frame(int lines);
  void set_drawing(bool drawing) { drawing_ = drawing; }
  // The VGC reads the scan-line control byte of a Super Hi-Res line in the blanking before it.
  std::uint8_t latch_control(int picture_line);

  // The byte the scanner has on the bus for a column (0-64, with the picture from 25) of a line counted from the
  // picture's top.
  [[nodiscard]] std::uint8_t scanner_byte(int h, int v, int lines) const;

  [[nodiscard]] emu::VideoView view(bool pal) const;
  void sync_state(emu::StateArchive& archive);

private:
  enum class Kind : std::uint8_t {
    Border, // `front`
    Dots,   // 14 dots in `front` and `back`
    Colour, // 14 dots whose neighbours give the colour
    Colour80,
    Blocks, // two 7-dot blocks, `front` and `back`
    Super320,
    Super640
  };
  struct Cell {
    Kind kind = Kind::Border;
    std::uint8_t front = 0, back = 0;
    std::uint16_t bits = 0; // the dots, or Super Hi-Res's two bytes
  };

  void fetch(int row, int cell);
  void fetch_apple2(int line, int column, Cell& cell);
  [[nodiscard]] std::uint8_t glyph(std::uint8_t code, int row) const;
  void latch_palette();
  void draw_row(int row);
  void draw_super(const Cell& cell, std::uint32_t* out);
  void draw_dots(const std::array<std::uint32_t, 14>& dots, std::uint32_t* out) const;
  [[nodiscard]] std::uint32_t scanner_address(int h, int v, int lines) const;

  std::span<const std::uint8_t> memory_, characters_;
  std::uint32_t position_ = 0; // cells fetched this frame, 65 a row
  std::array<Cell, kCells> cells_{};
  std::array<std::uint8_t, 200> controls_{};
  std::array<std::uint32_t, 16> palette_{};
  std::uint8_t control_ = 0; // this row's
  std::uint8_t fill_ = 0;    // the last colour drawn, for fill mode
  std::uint32_t frames_ = 0; // for flashing text
  bool drawing_ = true;
  std::vector<std::uint32_t> image_;
};

} // namespace vitrine::cores::apple2gs
