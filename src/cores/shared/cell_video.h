// SPDX-License-Identifier: GPL-2.0-or-later AND BSD-3-Clause
// copyright-holders:Dirk Best (the Apricot), Curt Coder (the Victor 9000)
// Derived from: MAME @ db241df3f0
//               src/mame/act/apricot.cpp and src/mame/act/victor9k.cpp (the displays' cells and attributes)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/crtc6845/crtc6845.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores {

// The display of two machines by the same designer, the Victor 9000 (Sirius 1) and the Apricot PC: an HD6845S that
// reads a word for each cell from a memory of its own, whose low bits say where in the main memory the cell's 16 rows
// of dots are. So a character set is just memory, and a picture is 2000 cells that each show their own. Text has cells
// of 10 dots and graphics of 16; both are 400 lines, interlaced. The word's top bits are the cell's attributes, which
// the two machines wire differently.
class CellVideo {
public:
  enum class Wiring : std::uint8_t {
    kVictor,  // the CRTC's own address chooses the dots of a cell (MA13) and the font's half of 128K (MA12)
    kApricot, // a port chooses the dots of a cell, and may blank the display
  };
  static constexpr int kWidth = 800;
  static constexpr int kHeight = 400;
  static constexpr std::size_t kCells = 0x800;
  static constexpr int kDotsPerClock = 3; // of the 15 MHz crystal, for each of the processor's

  // `memory`: the main memory, from 0.
  CellVideo(Wiring wiring, std::span<const std::uint8_t> memory);

  void power_on();
  // The Apricot's port.
  void set_text(bool text) { text_ = text; }
  void set_shown(bool shown) { shown_ = shown; }
  void set_reset(bool active);

  void run_to(std::int64_t clock);
  [[nodiscard]] bool display_enabled() const { return crtc_.disptmg(); }
  [[nodiscard]] bool vertical_sync() const { return crtc_.vsync(); }

  void write_index(std::uint8_t value) { crtc_.write_index(value); }
  void write_data(std::uint8_t value) { crtc_.write_data(value); }
  [[nodiscard]] std::uint8_t read_data() { return static_cast<std::uint8_t>(crtc_.read_data()); }

  // The cells, as the processor sees them.
  [[nodiscard]] std::span<std::uint8_t> cells() { return cells_; }
  [[nodiscard]] std::span<const std::uint8_t> cells() const { return cells_; }

  void set_colours(std::uint32_t normal, std::uint32_t bright);
  [[nodiscard]] const std::vector<std::uint32_t>& picture() const { return pixels_; }

  void sync_state(emu::StateArchive& archive);

  // The CRTC's listener.
  void crtc_hsync_on() {}
  void crtc_hsync_off() {}
  void crtc_vsync_on() {}
  void crtc_vsync_off() {}
  void crtc_hsync_final_character() {}
  int crtc_split_address(int, int) { return -1; }
  [[nodiscard]] bool crtc_has_split() const { return false; }

private:
  static constexpr int kTextDots = 10;
  static constexpr int kGraphicsDots = 16;

  // One row of a cell: its dots, the first in the lowest bit, and their colour number.
  struct Row {
    int dots = 0;
    int colour = 1;
  };

  void next_cell();
  [[nodiscard]] bool wide_cells() const;
  [[nodiscard]] Row victor_row(int cell) const;
  [[nodiscard]] Row apricot_row(int cell) const;
  void draw_cell();
  void end_line();
  void end_field();
  void publish();
  void colour_picture();
  [[nodiscard]] bool interlaced() const { return (crtc_.reg(8) & 3) == 3; }

  Wiring wiring_;
  std::span<const std::uint8_t> memory_;
  std::vector<std::uint8_t> cells_ = std::vector<std::uint8_t>(kCells * 2);
  devices::Crtc6845<CellVideo> crtc_;
  bool text_ = true;
  bool shown_ = false;
  bool reset_ = false;

  std::int64_t cell_start_ = 0; // in dots
  int cell_dots_ = kTextDots;
  int x_ = 0;                   // of the next cell drawn on this line
  int line_ = 0;                // of the field, counted from the first that shows
  int raster_ = 0;              // the raster address of the line being drawn
  bool drawn_ = false;          // something has been, on this line
  bool vsync_ = false;
  std::array<std::uint32_t, 3> colours_{0xFF000000, 0xFF1FA63A, 0xFF62FF7E};
  std::vector<std::uint8_t> screen_;       // colour numbers, as the beam draws them
  std::vector<std::uint8_t> shown_screen_; // and as the last field left them
  std::vector<std::uint32_t> pixels_;
};

} // namespace vitrine::cores
