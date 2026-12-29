// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Aaron Giles, Nathan Woods
// Derived from: MAME @ db241df3f0
//               src/devices/video/v9938.cpp (the command engine's timing table and Graphic 7's sprite colours)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::devices {

// The Yamaha V9938 (MSX2) and V9958 (MSX2+) video display processors. Vitrine's own, written from Yamaha's
// V9938 Technical Data Book and V9958 manual; two tables of numbers come from MAME's v9938.cpp (BSD-3-Clause):
// what each command costs per pixel or byte in each display and sprite setting, and the fixed sprite colours of
// Graphic 7 (see README.md).
//
// Time is the dot clock (the master clock / 4) as an absolute count, the same 342 dots a line as the TMS9918A,
// so a machine converts its CPU cycles to dots the same way for either chip. Every port access carries its dot
// and catches the chip up first; the machine calls run_to() at next_event() (each line's end, where the line is
// drawn and the interrupts can change) and at the end of its frame.
//
// A line is drawn whole at its end. The picture is kWidth dots wide (the 512-dot display with its borders) and
// two output rows a line, so an interlaced frame keeps both fields: each field's lines go in their own rows,
// and a frame that isn't interlaced repeats every line. Pixels are 0xAARRGGBB.
//
// The command engine (R32-R46) works in the background, its cost in dots per pixel or byte taken from the
// timing table and accrued across port accesses; the CPU-fed commands (LMMC, HMMC, LMCM) pause at each byte
// until the CPU writes R44 or reads S7. Commands work in the bitmap modes (Graphic 4 to 7); on the V9958 with
// CMD set they also work outside them, in Graphic 7's coordinates.
class V9938 {
public:
  enum class Model : std::uint8_t { V9938, V9958 };

  using Pixel = std::uint32_t;
  using Time = std::int64_t;

  static constexpr int kLineDots = 342;
  static constexpr int kWidth = 568;    // 26 dots of left border, the 512-dot display, 30 of right border
  static constexpr int kMaxLines = 306; // the most visible lines a frame has (313 at 50 Hz, less 7)

  // `expansion`: the chip's 64K of expansion RAM fitted beside the VRAM. It is never shown: R45's MXC points the data
  // port at it, MXS and MXD the commands.
  explicit V9938(Model model = Model::V9938, bool pal = false, int vram_kb = 128, bool expansion = false);

  [[nodiscard]] Model model() const { return model_; }
  [[nodiscard]] bool v9958() const { return model_ == Model::V9958; }
  [[nodiscard]] int lines() const { return pal_ ? 313 : 262; }
  [[nodiscard]] int visible_lines() const { return lines() - (pal_ ? 7 : 19); }
  [[nodiscard]] Time frame_dots() const { return static_cast<Time>(lines()) * kLineDots; }

  // A power-on: VRAM cleared and the registers reset, the raster at line 0 at `frame_start`.
  void power_on(Time frame_start = 0);
  // /RESET: the registers, status and palette back to their power-on values; VRAM keeps what it holds.
  void reset();

  // The CPU's ports, at dot `t`: #0 VRAM data, #1 control (address and register writes; status reads), #2 the
  // palette, #3 indirect register writes (the register R17 points at).
  void write_data(std::uint8_t value, Time t);
  [[nodiscard]] std::uint8_t read_data(Time t);
  void write_control(std::uint8_t value, Time t);
  [[nodiscard]] std::uint8_t read_status(Time t);
  void write_palette(std::uint8_t value, Time t);
  void write_indirect(std::uint8_t value, Time t);
  // A mouse on the colour bus: how far it has moved, and its two buttons. The chip looks at it in its mouse mode only.
  void move_mouse(int dx, int dy);
  void set_mouse_switches(bool first, bool second);

  // The V9958's wait function (WTE, R25 bit 2): the dot before which the CPU may not access a port again,
  // because the chip is still doing its last VRAM access. 0 when WTE is off.
  [[nodiscard]] Time port_ready() const { return (regs_[25] & 0x04) != 0 ? ready_ : 0; }

  void run_to(Time t);
  // The next dot at which something the machine sees can change: the end of the current line.
  [[nodiscard]] Time next_event() const { return pos_ - pos_ % kLineDots + kLineDots; }
  // /INT: the frame flag with IE0 (R1 bit 5), or the line flag with IE1 (R0 bit 4).
  [[nodiscard]] bool interrupt() const {
    return ((regs_[1] & 0x20) != 0 && (status_[0] & 0x80) != 0) || ((regs_[0] & 0x10) != 0 && (status_[1] & 0x01) != 0);
  }

  // The picture: kWidth x (visible_lines() * 2).
  [[nodiscard]] const Pixel* pixels() const { return frame_.data(); }

  // ---- for debuggers and tests (no side effects) ----
  [[nodiscard]] std::uint8_t reg(int r) const { return regs_[static_cast<std::size_t>(r & 63)]; }
  [[nodiscard]] std::uint8_t status() const { return status_[0]; }
  [[nodiscard]] std::vector<std::uint8_t>& vram() { return vram_; }
  [[nodiscard]] std::vector<std::uint8_t>& expansion() { return expansion_; } // empty: none fitted

  void sync_state(emu::StateArchive& ar);

private:
  // The display mode as one number: R0's M3-M5 (bits 1-3) where they are, M1 (text, R1 bit 4) as 16 and M2
  // (multicolour, R1 bit 3) as 1. Graphic 1 to 7 are then 0, 2, 4, 6, 8, 10 and 14 (12 is no mode), Text 1 16
  // and Text 2 20.
  enum Mode : int {
    kGraphic1 = 0,
    kMulticolour = 1,
    kGraphic2 = 2,
    kGraphic3 = 4,
    kGraphic4 = 6,
    kGraphic5 = 8,
    kGraphic6 = 10,
    kGraphic7 = 14,
    kText1 = 16,
    kText2 = 20,
  };
  // The command codes (R46's top nibble). 1-3 are no command.
  enum Command : int {
    kStop = 0,
    kPoint = 4,
    kPset = 5,
    kSrch = 6,
    kLine = 7,
    kLmmv = 8,
    kLmmm = 9,
    kLmcm = 10,
    kLmmc = 11,
    kHmmv = 12,
    kHmmm = 13,
    kYmmm = 14,
    kHmmc = 15,
  };

  [[nodiscard]] int mode() const;
  [[nodiscard]] static bool is_text(int mode) { return mode >= kText1; }
  [[nodiscard]] static bool is_bitmap(int mode) { return mode >= kGraphic4 && mode <= kGraphic7; }
  // Graphic 6 and 7 interleave VRAM's two 64K banks: even bytes in the first, odd in the second.
  [[nodiscard]] static bool is_interleaved(int mode) { return mode >= kGraphic6 && mode <= kGraphic7; }
  // The modes the command engine works in: Graphic 4 to 7.
  [[nodiscard]] static bool is_command_mode(int mode) { return is_bitmap(mode) && mode % 2 == 0 && mode != 12; }
  // A bitmap mode's line in pixels, and how many pixels a byte holds.
  [[nodiscard]] static int line_width(int mode) { return mode == kGraphic5 || mode == kGraphic6 ? 512 : 256; }
  [[nodiscard]] static int pixels_per_byte(int mode) { return mode == kGraphic5 ? 4 : mode == kGraphic7 ? 1 : 2; }
  [[nodiscard]] static int pixel_mask(int mode) { return 0xFF >> (8 - 8 / pixels_per_byte(mode)); }
  // A pixel's bit position within its byte (the leftmost pixel in the top bits).
  [[nodiscard]] static int pixel_shift(int mode, int x) {
    const int per_byte = pixels_per_byte(mode);
    return (per_byte - 1 - (x & (per_byte - 1))) * 8 / per_byte;
  }
  // A bitmap address as the chip uses it, to where it is in VRAM.
  [[nodiscard]] static int physical(int mode, int address) {
    return is_interleaved(mode) ? ((address & 1) << 16) | ((address >> 1) & 0xFFFF) : address;
  }

  std::uint8_t& vram_at(int address) { return vram_[static_cast<unsigned>(address) & (vram_.size() - 1)]; }
  // R45's bits that choose the expansion RAM.
  static constexpr int kPortExpansion = 0x40, kDestExpansion = 0x20, kSourceExpansion = 0x10; // MXC, MXD, MXS
  [[nodiscard]] bool uses_expansion(int bit) const { return (regs_[45] & bit) != 0 && !expansion_.empty(); }
  // Its address: the bitmap address, halved in the interleaved modes, which leaves out their second bank.
  std::uint8_t& expansion_at(int mode, int address) {
    return expansion_[static_cast<unsigned>(is_interleaved(mode) ? address >> 1 : address) & (expansion_.size() - 1)];
  }
  // The byte holding pixel (x, y) of a bitmap mode, and the pixel's value; in the expansion RAM for the commands.
  std::uint8_t& bitmap_byte(int mode, int x, int y, bool expansion = false);
  int read_pixel(int mode, int x, int y, bool expansion = false);
  // A command's write of one pixel, through R46's logical operation (and its transparency bit).
  void write_pixel(int x, int y, int value);

  // A 9- or 10-bit command coordinate from its register pair (R32/33 up), and back.
  [[nodiscard]] int register_pair(int r) const;
  void set_register_pair(int r, int value);

  void set_register(int r, std::uint8_t value);
  void start_command();
  void stop_command();
  [[nodiscard]] int command_cost() const;
  void step_command();

  // The picture.
  [[nodiscard]] static Pixel rgb(int red, int green, int blue, int max = 7);
  [[nodiscard]] static Pixel graphic7_colour(int value);
  [[nodiscard]] Pixel palette_colour(int index) const;
  [[nodiscard]] Pixel bitmap_pixel(int mode, int x, int y);
  [[nodiscard]] int pattern_colour(int mode, int x, int y);
  void draw_sprites(int mode, int y, Pixel* line);
  void end_line();

  // The next VRAM access through the data port (address auto-increment, R14's page carry).
  std::uint8_t& port_access();
  [[nodiscard]] bool mouse_mode() const { return (regs_[8] & 0xC0) == 0x80; } // MS set and LP clear

  Model model_;
  bool pal_;
  std::vector<std::uint8_t> vram_;
  std::vector<std::uint8_t> expansion_;
  std::vector<Pixel> frame_;
  std::array<std::uint8_t, 64> regs_{};
  std::array<std::uint8_t, 16> status_{};
  std::array<Pixel, 16> palette_{};

  // The ports.
  int address_ = 0;                   // the VRAM address's low 14 bits (R14 holds the top three)
  std::uint8_t latch_ = 0;            // the first byte of a control pair
  bool second_ = false;               // the next control write is the second of a pair
  std::uint8_t buffer_ = 0;           // the read-ahead / write buffer
  std::uint8_t palette_red_blue_ = 0; // the first byte of a palette pair
  bool palette_second_ = false;       // the next palette write is the second (green)

  int mouse_x_ = 0; // moved since the last look
  int mouse_y_ = 0;
  std::uint8_t mouse_switches_ = 0; // as in status register 1

  // The raster.
  Time pos_ = 0;           // dots run (absolute)
  Time ready_ = 0;         // see port_ready()
  int line_ = 0;           // the line pos_ is in
  int blink_ = 0;          // frames until the blink (R13) next flips
  bool alternate_ = false; // the blink's alternate phase: Text 2's second colours, the other page

  // The command being run, its operands latched when it started (so a mode change doesn't move it).
  int command_ = kStop;
  int logical_op_ = 0; // R46's low nibble
  int source_x_ = 0, source_y_ = 0, dest_x_ = 0, dest_y_ = 0;
  int size_x_ = 0, size_y_ = 0; // NX, NY (in bytes for the high-speed commands)
  int step_x_ = 1, step_y_ = 1; // DIX, DIY as +1 or -1 (times the pixels a byte for the high-speed ones)
  int count_ = 0;               // pixels or bytes done in the current row; LINE's steps
  int line_error_ = 0;          // LINE's Bresenham error term
  int credit_ = 0;              // work accrued toward the next step, in dots x 13662 (see run_to)
  int command_mode_ = 0;        // the display mode the command addresses VRAM in
};

} // namespace vitrine::devices
