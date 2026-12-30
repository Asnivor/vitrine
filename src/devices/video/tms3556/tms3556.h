// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Raphael Nabet
// Derived from: MAME @ db241df3f0 src/devices/video/tms3556.h, tms3556.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::devices {

// Texas Instruments' TMS3556 video display processor, the Exelvision EXL 100's and Exeltel's VDP
// (README.md). Its picture is 336 pixels wide: 8 left border, 40 eight-pixel characters (320), 8
// right border; and 252 lines: one top border line, 250 active lines (25 rows of 10 lines), one
// bottom border line. A PAL frame is 313 lines at 50 Hz (BT2 clear, 250 active lines); NTSC (BT2
// set) has 262 lines and 210 active lines.
//
// The CPU reaches the chip through five ports (the machine's I/O space):
//   vram_r()     read the VRAM through the address latch
//   vram_w()     write the VRAM through the address latch
//   reg_r()      read the register port (the status is not modelled: MAME returns 0)
//   reg_w()      the register pointer and data
//   initptr_r()  set the read pointer (P40 on the EXL 100; the TAL's latch)
// The machine calls tick_line() once per scanline; each call advances the raster, draws the line
// into pixels(), and at the vblank point restores the frame's background and name-table state.
// Pixels are 0xAARRGGBB from the 3-bit RGB palette (index bit 0 red, bit 1 green, bit 2 blue).
class Tms3556 {
public:
  static constexpr int kLeftBorder = 8;
  static constexpr int kActiveWidth = 320;
  static constexpr int kRightBorder = 8;
  static constexpr int kTotalWidth = kLeftBorder + kActiveWidth + kRightBorder; // 336
  static constexpr int kTopBorder = 1;
  static constexpr int kActiveHeightPal = 250;
  static constexpr int kActiveHeightNtsc = 210;
  static constexpr int kBottomBorder = 1;
  static constexpr int kTotalHeight = kTopBorder + kActiveHeightPal + kBottomBorder; // 252 visible lines
  static constexpr int kLinesPerFramePal = 313;
  static constexpr int kLinesPerFrameNtsc = 262;
  static constexpr int kVramSize = 0x10000;

  Tms3556();

  // Power-on clears the VRAM and registers. Reset clears the registers and raster state, keeping
  // what VRAM holds (the machine's reset takes its picture from the ROM's reinitialisation, as
  // MAME's tms3556 has no reset of its own).
  void power_on();
  void reset();

  // ---- the CPU's ports ----
  [[nodiscard]] std::uint8_t vram_r();
  void vram_w(std::uint8_t data);
  [[nodiscard]] std::uint8_t reg_r();
  void reg_w(std::uint8_t data);
  [[nodiscard]] std::uint8_t initptr_r();

  // ---- video timing ----
  // One scanline (MAME's tms3556_device::interrupt()): draw the line, and at the vblank point
  // reset the name offset, character line counter and colours.
  void tick_line();
  [[nodiscard]] bool bt2() const { return (control_regs_[4] & 0x40) != 0; }
  [[nodiscard]] int active_height() const { return bt2() ? kActiveHeightNtsc : kActiveHeightPal; }
  [[nodiscard]] int lines_per_frame() const { return bt2() ? kLinesPerFrameNtsc : kLinesPerFramePal; }

  [[nodiscard]] const std::uint32_t* pixels() const { return pixels_.data(); }
  [[nodiscard]] static std::uint32_t colour(int index);
  [[nodiscard]] std::vector<std::uint8_t>& vram() { return vram_; }
  [[nodiscard]] const std::vector<std::uint8_t>& vram() const { return vram_; }

  // ---- for tests and debuggers ----
  [[nodiscard]] int scanline() const { return scanline_; }
  [[nodiscard]] std::uint8_t control_reg(int index) const { return control_regs_[static_cast<std::size_t>(index & 7)]; }
  [[nodiscard]] std::uint16_t address_reg(int index) const { return address_regs_[static_cast<std::size_t>(index & 7)]; }
  [[nodiscard]] bool blink() const { return blink_ != 0; }
  [[nodiscard]] int bg_color() const { return bg_colour_; }
  [[nodiscard]] int char_line_counter() const { return char_line_counter_; }
  [[nodiscard]] int name_offset() const { return name_offset_; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class DmaMode : std::uint8_t { Read, Write };
  enum Mode : std::uint8_t { kModeOff = 0, kModeText = 1, kModeBitmap = 2, kModeMixed = 3 };

  [[nodiscard]] std::uint8_t read_byte(std::uint16_t address) const {
    return vram_[static_cast<std::size_t>(address)];
  }
  void write_byte(std::uint16_t address, std::uint8_t data) {
    vram_[static_cast<std::size_t>(address)] = data;
  }

  void draw_line(int line);
  void draw_line_empty(std::uint32_t* out);
  void draw_line_text_common(std::uint32_t* out);
  void draw_line_bitmap_common(std::uint32_t* out);
  void draw_line_text(std::uint32_t* out);
  void draw_line_bitmap(std::uint32_t* out);
  void draw_line_mixed(std::uint32_t* out);
  void start_vblank();

  std::array<std::uint8_t, 8> control_regs_{};
  std::array<std::uint16_t, 8> address_regs_{};
  std::uint8_t reg_ = 0, reg2_ = 0;  // the register pointer and its return value
  bool row_col_written_ = false;
  bool bamp_written_ = false;
  std::uint16_t colrow_ = 0;
  DmaMode vdp_acmpxy_mode_ = DmaMode::Write;
  std::uint16_t vdp_acmpxy_ = 0;
  std::uint16_t vdp_acmp_ = 0;
  bool init_read_ = false;

  int scanline_ = 0;
  int blink_ = 0, blink_count_ = 0;
  int bg_colour_ = 0;
  int name_offset_ = 0;
  int cg_flag_ = 0;
  int char_line_counter_ = 0;
  std::array<int, 40> dbl_h_phase_{};

  std::vector<std::uint8_t> vram_;
  std::vector<std::uint32_t> pixels_;
};

} // namespace vitrine::devices
