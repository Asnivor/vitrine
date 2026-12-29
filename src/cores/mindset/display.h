// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Olivier Galibert
// Derived from: MAME @ db241df3f0 src/mame/misc/mindset.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::mindset {

// The Mindset's display: it shows 16,000 or 32,000 bytes of the 32K of video memory in sixteen of 512 colours, on a
// television's raster. A frame here is a field, 262.5 lines, which begins with the vertical blanking.
class Display {
public:
  static constexpr int kFrameClocks = 100'100; // 6 MHz over 59.94 Hz
  static constexpr int kWidth = 752;           // dots of 14.3 MHz
  static constexpr int kHeight = 480;

  explicit Display(std::span<const std::uint8_t> memory);

  void reset();

  // Ports 8320h and 8322h.
  [[nodiscard]] std::uint16_t read_register() const;
  void write_register(std::uint16_t value);
  [[nodiscard]] std::uint16_t control() const { return control_; }
  void write_control(std::uint16_t value) { control_ = value; }

  // Draws the lines that have begun by then. `clock` counts since the start.
  void run_to(std::int64_t clock);
  [[nodiscard]] std::int64_t next_event() const { return next_line_; }
  [[nodiscard]] bool blanking_interrupt() const { return blanking_; }
  // The raster has come to the place that a program chose.
  [[nodiscard]] bool position_interrupt() const { return at_position_; }

  [[nodiscard]] const std::vector<std::uint32_t>& picture() const { return picture_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kLines = 262;
  static constexpr int kFirstLine = 22; // of the picture
  static constexpr int kRowsPerLine = 2;

  // How the memory's bits make a line.
  struct Mode {
    int bits = 0;  // of a pixel; 0: nothing is shown
    int width = 1; // dots of a pixel
    bool rows_400 = false;
    bool ibm = false; // even and odd lines lie 8K apart, as in IBM's colour adapter
    std::array<std::uint8_t, 16> pens{};
  };

  [[nodiscard]] Mode mode() const;
  [[nodiscard]] int top_row() const;
  [[nodiscard]] int position_line() const;
  [[nodiscard]] std::uint8_t at(int address) const;
  void draw_row(int row, const Mode& shown);

  std::span<const std::uint8_t> memory_;
  std::vector<std::uint32_t> picture_;
  std::array<std::uint32_t, 16> palette_{};
  std::uint16_t control_ = 0;
  std::uint16_t screen_position_ = 0;
  std::uint16_t interrupt_position_ = 0;
  std::uint8_t border_ = 0;
  bool blanking_ = false;
  bool at_position_ = false;
  int line_ = 0; // the next one
  std::int64_t frame_start_ = 0;
  std::int64_t next_line_ = 0;
};

} // namespace vitrine::cores::mindset
