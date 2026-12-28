// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder, AJR
// Derived from: MAME @ db241df3f0 src/devices/video/i8275.cpp and i8275.h (the Intel 8275 CRT controller's commands,
//   registers, character attributes, row buffers, DMA requests and timing)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.
//   A Vitrine device driven in character clocks (run_to) with a Host interface instead of MAME's
//   timers and delegates, a single 8275 (not MAME's multi-CRTC chain) and the 8276 differences left out.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// The Intel 8275 programmable CRT controller: the display chip of the Radio-86RK family. It reads a
// row of characters through the 8257 DMA controller (its DRQ asks for one byte at a time), applies
// the field, character and line attributes, the cursor and the blink, and presents each displayed
// character to the machine's character generator through Host::crtc_draw_character.
//
// Time is the chip's CCLK, the character clock (the Radio-86RK's is 16 MHz / 12): one character clock
// is run_to()'s unit, and one scanline is (characters_per_row + hrtc_count) character clocks. The
// machine advances the chip to its own time before each CPU instruction and at its frame's end.
// The 8275's outputs go through Host, whose virtual calls happen only at events (a DMA request, an
// interrupt and each displayed character, about 16,000 a frame), never in per-cycle CPU code:
//
//   void crtc_drq(bool asserted);   // to the 8257's channel 2 DREQ
//   void crtc_irq(bool asserted);   // the 8275's IRQ pin
//   void crtc_draw_character(int x, int y, int line_count, int char_code, int attr_code);
//
// The attribute bits handed to crtc_draw_character are the 8275's pins: bit 7 LA1, bit 6 LA0 (the
// line attribute code), bit 5 LTEN (underline/light enable), bit 4 RVV (reverse video), bit 3 GPA1,
// bit 2 GPA0, bit 1 VSP (video suppression) and bit 0 HLGT (highlight).
class I8275Host {
public:
  virtual ~I8275Host() = default;
  virtual void crtc_drq(bool asserted) = 0;
  virtual void crtc_irq(bool asserted) = 0;
  virtual void crtc_draw_character(int x, int y, int line_count, int char_code, int attr_code) = 0;
};

// The 8275's attribute pin positions, as MAME's i8275_attributes namespace.
namespace i8275_attributes {
inline constexpr int kLa1 = 7, kLa0 = 6, kLten = 5, kRvv = 4, kGpa1 = 3, kGpa0 = 2, kVsp = 1, kHlgt = 0;
} // namespace i8275_attributes

class I8275 {
public:
  static constexpr int kMaxCharacters = 80;

  I8275(I8275Host& host, int character_width = 6) : host_(host), character_width_(character_width) { reset(); }

  // ---- the host and configuration ----
  void set_character_width(int width) { character_width_ = width; }
  [[nodiscard]] int character_width() const { return character_width_; }

  // Power-on / machine reset: every register, buffer and counter cleared.
  void reset();

  // Advance the chip to the absolute character clock `char_clock`. Calls the host for any DMA
  // requests, interrupts and displayed characters that fall in between.
  void run_to(std::int64_t char_clock);
  [[nodiscard]] std::int64_t time() const { return char_time_; }

  // The CPU's two ports: offset 0 parameter data, offset 1 command/status.
  std::uint8_t read(int offset);
  void write(int offset, std::uint8_t data);

  // The 8257's DMA acknowledge write (channel 2): a character byte for the row buffer (or the
  // character FIFO after a field attribute).
  void dack_write(std::uint8_t data);

  // The light pen input (its edge latches the column and row and sets ST_LP).
  void set_light_pen(bool state);

  // ---- the geometry, from registers 0-3 ----
  [[nodiscard]] bool double_spaced_rows() const { return (params_[0] & 0x80) != 0; }
  [[nodiscard]] int characters_per_row() const { return (params_[0] & 0x7F) + 1; }
  [[nodiscard]] int character_rows_per_frame() const { return (params_[1] & 0x3F) + 1; }
  [[nodiscard]] int vrtc_row_count() const { return (params_[1] >> 6) + 1; }
  [[nodiscard]] int underline() const { return params_[2] >> 4; }
  [[nodiscard]] int scanlines_per_row() const { return (params_[2] & 0x0F) + 1; }
  [[nodiscard]] bool offset_line_counter() const { return (params_[3] & 0x80) != 0; }
  [[nodiscard]] bool visible_field_attribute() const { return (params_[3] & 0x40) != 0; }
  [[nodiscard]] int cursor_format() const { return (params_[3] >> 4) & 0x03; }
  [[nodiscard]] int hrtc_count() const { return ((params_[3] & 0x0F) + 1) * 2; }
  [[nodiscard]] int hrtc_characters() const { return hrtc_count(); }
  [[nodiscard]] int dma_burst_count() const { return 1 << (params_[8] & 0x03); }
  [[nodiscard]] int dma_burst_space() const {
    const int space = (params_[8] >> 2) & 0x07;
    return space != 0 ? space * 8 - 1 : 0;
  }
  [[nodiscard]] int columns_total() const { return characters_per_row() + hrtc_count(); }
  [[nodiscard]] int lines_total() const {
    return (character_rows_per_frame() + vrtc_row_count()) * scanlines_per_row();
  }
  [[nodiscard]] int active_width() const { return characters_per_row() * character_width_; }
  [[nodiscard]] int active_height() const { return character_rows_per_frame() * scanlines_per_row(); }
  [[nodiscard]] int total_width() const { return columns_total() * character_width_; }
  [[nodiscard]] int total_height() const { return lines_total(); }

  // ---- outputs and state, for the machine, the debugger and tests ----
  [[nodiscard]] bool drq() const { return drq_; }
  [[nodiscard]] bool irq() const { return irq_; }
  [[nodiscard]] bool hrtc() const { return hrtc_; }
  [[nodiscard]] bool vrtc() const { return vrtc_; }
  [[nodiscard]] int line_counter() const { return line_counter_; }
  [[nodiscard]] std::uint8_t status() const { return status_; }
  [[nodiscard]] std::uint8_t param(int index) const {
    return index >= 0 && index < kParamCount ? params_[static_cast<std::size_t>(index)] : 0;
  }
  [[nodiscard]] int scanline() const { return scanline_; }
  [[nodiscard]] int line_position() const { return line_pos_; }
  [[nodiscard]] std::uint8_t row_character(int buffer, int index) const {
    return index >= 0 && index < kMaxCharacters ? buffer_[static_cast<std::size_t>(buffer & 1)]
                                                                   [static_cast<std::size_t>(index)]
                                                : 0;
  }

  void sync_state(emu::StateArchive& ar);

private:
  static constexpr int kParamCount = 9;
  static constexpr int kRegScn1 = 0, kRegScn2 = 1, kRegScn3 = 2, kRegScn4 = 3, kRegCurCol = 4, kRegCurRow = 5,
                        kRegLpenCol = 6, kRegLpenRow = 7, kRegDma = 8;
  enum Command : int {
    kCmdReset = 0,
    kCmdStartDisplay = 1,
    kCmdStopDisplay = 2,
    kCmdReadLightPen = 3,
    kCmdLoadCursor = 4,
    kCmdEnableInterrupt = 5,
    kCmdDisableInterrupt = 6,
    kCmdPresetCounters = 7
  };
  enum StatusBits : int {
    kStIe = 0x40,
    kStIr = 0x20,
    kStLp = 0x10,
    kStIc = 0x08,
    kStVe = 0x04,
    kStDu = 0x02,
    kStFo = 0x01
  };
  enum CharAttrBits : int { kCaH = 0x01, kCaB = 0x02, kCaCccc = 0x3C, kCaLten = 0x01, kCaVsp = 0x02 };
  enum FieldAttrBits : int { kFach = 0x01, kFacb = 0x02, kFacg = 0x0C, kFacr = 0x10, kFacu = 0x20 };
  enum SpecialChar : int {
    kSccEndOfRow = 0xF0,
    kSccEndOfRowDma = 0xF1,
    kSccEndOfScreen = 0xF2,
    kSccEndOfScreenDma = 0xF3
  };

  void tick_char();
  void scanline_tick();
  void vrtc_start();
  void dma_start();
  void recompute_parameters();
  void set_drq_line(bool asserted);
  void set_irq_line(bool asserted);
  void service_drq();
  std::pair<std::uint8_t, std::uint8_t> char_from_buffer(int sx, int rc, int lc, int& end_of_row, int blank_row);

  I8275Host& host_;
  int character_width_ = 6;

  std::uint8_t status_ = 0;
  std::array<std::uint8_t, kParamCount> params_{};
  int param_index_ = 0;
  int param_end_ = 0;

  std::array<std::array<std::uint8_t, kMaxCharacters>, 2> buffer_{};
  std::array<std::array<std::uint8_t, 16>, 2> fifo_{};
  int buffer_dma_ = 0;
  int buffer_index_ = 0;
  int fifo_index_ = 0;
  int fifo_out_index_ = 0;
  int dma_index_ = 0;
  std::uint8_t dma_last_char_ = 0;

  bool drq_ = false;
  bool irq_ = false;
  bool hrtc_ = false;
  bool vrtc_ = false;
  int line_counter_ = 0;
  std::int64_t drq_time_ = 0;
  int drq_delay_ = -1; // -1: no request scheduled; >= 0: character clocks until the request

  bool light_pen_ = false;

  int scanline_ = 0;
  int line_pos_ = 0;
  std::int64_t char_time_ = 0;
  bool started_ = false;
  int irq_scanline_ = 0;
  int vrtc_scanline_ = 0;
  int vrtc_drq_scanline_ = 0;
  bool dma_stop_ = true;
  bool dma_begun_ = false; // Start Display has been given since the last Reset
  bool end_of_screen_ = false;
  bool preset_ = false;

  int cursor_blink_ = 0;
  int char_blink_ = 0;
  std::uint8_t stored_attr_ = 0;
  std::uint8_t field_attr_ = 0;
};

} // namespace vitrine::devices
