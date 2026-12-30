// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0
//               src/mame/amstrad/ams40041.cpp (github.com/mamedev/mame): the registers, how the four planes share
//   the memory with the CGA's modes, and the status register
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/ibmpc/color_monitor.h"
#include "cores/ibmpc/time.h"
#include "emu/state_archive.h"
#include "emu/types.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::ibmpc {

// The Amstrad PC1512's display chip, the AMS40041: a CGA with 64 KB and one mode more, 640 by 200 in sixteen colours
// from four planes. A write goes to whichever planes are asked for, and a read comes from one. In the CGA's graphics
// modes every plane takes the byte. There is no snow, and only an RGBI output.
//
// It has what a program needs of the 6845 and no more: the lines and fields are always the same length, and only the
// height of a character, the cursor, the start address and the light pen can be set (the PC1512 Technical Reference
// Manual, 1.11).
class AmstradVideo {
public:
  static constexpr std::uint32_t kWindowBytes = 0x4000;

  explicit AmstradVideo(std::span<const std::uint8_t> font);

  void reset();
  void run_to(std::int64_t time);
  // How long an access that starts now has to wait for its turn between the display's, in clocks of the processor's.
  [[nodiscard]] int wait(std::int64_t time, std::int64_t clock_ticks) const;

  // Ports 3D0h to 3DFh, by the low four bits. Run to the time of the access first.
  std::uint8_t read_port(int port);
  void write_port(int port, std::uint8_t value);
  [[nodiscard]] std::uint8_t peek_port(int port) const;

  [[nodiscard]] std::uint8_t read_memory(std::uint32_t address) const;
  void write_memory(std::uint32_t address, std::uint8_t value);

  [[nodiscard]] std::uint32_t fields() const { return monitor_.fields(); }
  [[nodiscard]] emu::VideoView video() const { return monitor_.video(); }
  std::span<std::uint8_t> memory() { return memory_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kPlanes = 4;
  static constexpr int kRegisters = 18;

  [[nodiscard]] bool text_80() const { return (mode_ & 0x03) == 0x01; }
  [[nodiscard]] bool graphics() const { return (mode_ & 0x02) != 0; }
  [[nodiscard]] bool planar() const { return (mode_ & 0x12) == 0x12; }
  [[nodiscard]] bool enabled() const { return (mode_ & 0x08) != 0; }
  void set_mode(std::uint8_t value);
  void update_colors();
  void write_timing(std::uint8_t value);
  void next_character();
  void next_line();
  [[nodiscard]] int column() const { return line_dot_ / character_width_; }
  [[nodiscard]] bool displaying() const;
  [[nodiscard]] bool on_cursor() const;
  [[nodiscard]] std::uint16_t address() const { return static_cast<std::uint16_t>(row_start_ + column()); }
  void fetch();
  void draw_to(int dot);
  void draw_text(int from, int to, std::uint8_t* line) const;

  ColorMonitor monitor_{ColorMonitor::Output::kRgb};
  std::vector<std::uint8_t> font_;
  // A word of four planes to an address in the graphics modes, blue last; the text modes use the first 16 KB as they
  // are.
  std::vector<std::uint8_t> memory_;
  std::array<std::uint8_t, kRegisters> timing_{}; // the 6845's registers
  std::uint8_t timing_index_ = 0;
  int line_dot_ = 0; // where the character on the beam begins, from the first of the line
  int line_ = 0;     // from the first of the picture
  int raster_ = 0;   // the line of the character
  std::uint16_t row_start_ = 0;

  std::uint8_t mode_ = 0;
  std::uint8_t color_ = 0;
  std::uint8_t write_planes_ = 15;
  std::uint8_t read_plane_ = 0;
  std::uint8_t border_ = 0;
  bool toggle_ = false;
  bool light_pen_latched_ = false;

  std::int64_t now_ = 0; // in dots
  std::int64_t character_start_ = 0;
  int character_width_ = 16;
  int drawn_ = 0;                               // dots of this character already on the screen
  std::array<std::uint16_t, kPlanes> planes_{}; // the character's two bytes from each; text has them in the first
  std::array<std::uint8_t, 4> palette_{};
  std::uint32_t blink_ = 0;
};

} // namespace vitrine::cores::ibmpc
