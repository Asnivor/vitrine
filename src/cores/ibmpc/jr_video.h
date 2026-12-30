// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Wilbert Pol
// Derived from: MAME @ db241df3f0
//               src/mame/pc/pc_t1t.cpp (github.com/mamedev/mame): the two gate arrays' registers, how the page
//   register splits the memory's address, and the pixel formats
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/ibmpc/color_monitor.h"
#include "cores/ibmpc/time.h"
#include "devices/video/crtc6845/crtc6845.h"
#include "emu/state_archive.h"
#include "emu/types.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::ibmpc {

// The PCjr's video and the Tandy 1000's: a 6845 and a gate array that show up to 32 KB of the computer's own memory, in
// the CGA's modes and three more, 160 and 320 dots of sixteen colours and 640 of four, with every colour sent through a
// palette. The Tandy keeps the CGA's two registers and adds the gate array's; the PCjr has the gate array's alone.
//
// The picture is drawn a character at a time as the Cga class does, and the palette is applied at the beam, so a change
// in the middle of a character shows from the dot it is made at.
class JrVideo {
public:
  enum class Kind : std::uint8_t {
    kPcjr,
    kTandy,
    kTandyX, // the 1000 TX's, with an extended page register
    kTandyE  // the 1000 TL's and SL's, with 640 dots of sixteen colours
  };
  using Output = ColorMonitor::Output;

  static constexpr std::uint32_t kWindowBytes = 0x8000;

  // `memory` is the part of the computer's memory that can be shown, a power of two of at most 128 KB. A PCjr with its
  // first 64 KB alone has half the bandwidth.
  JrVideo(Kind kind, Output output, std::span<const std::uint8_t> font, std::span<const std::uint8_t> memory);

  void reset();
  void run_to(std::int64_t time);

  // Ports 3D0h to 3DFh, by the low four bits. Run to the time of the access first.
  std::uint8_t read_port(int port);
  void write_port(int port, std::uint8_t value);

  // Where in the memory a processor's access to the window at B8000h goes.
  [[nodiscard]] std::uint32_t window_address(std::uint32_t address) const {
    return (static_cast<std::uint32_t>(page_ >> 3 & 7) << 14 | (address & (kWindowBytes - 1))) & memory_mask_;
  }

  // The later Tandys' mode of 64 KB has a window of its own at A0000h.
  [[nodiscard]] bool wide_window() const { return (mode_selection_ & 2) != 0; }
  [[nodiscard]] std::uint32_t wide_window_address(std::uint32_t address) const {
    return (static_cast<std::uint32_t>(page_ >> 5 & 1) << 16 | (address & 0xFFFF)) & memory_mask_;
  }

  [[nodiscard]] bool vsync() const { return crtc_vsync_; }
  // When the CRTC next starts a line, on which alone its vertical pulse changes.
  [[nodiscard]] std::int64_t next_line() const;
  [[nodiscard]] std::uint32_t fields() const { return monitor_.fields(); }
  [[nodiscard]] emu::VideoView video() const { return monitor_.video(); }

  void sync_state(emu::StateArchive& archive);

  // The CRTC's listener.
  void crtc_hsync_on() {}
  void crtc_hsync_off() {}
  void crtc_vsync_on() {}
  void crtc_vsync_off() {}
  void crtc_hsync_final_character() {}
  int crtc_split_address(int, int) { return -1; }
  bool crtc_has_split() const { return false; }

private:
  enum class Format : std::uint8_t { kText, kTwoColor, kFourColor, kFourColorWide, kSixteenColor, kSixteenColorWide };

  void apply_mode();
  void write_gate_array(std::uint8_t value);
  void write_crtc(std::uint8_t value);
  [[nodiscard]] bool extended_addressing() const;
  void update_addressing();
  [[nodiscard]] std::uint32_t fetch_address() const;
  void fetch();
  void fetch_wide();
  void decode();
  void decode_text();
  void draw_to(int dot);
  void next_character();
  void update_syncs();
  [[nodiscard]] CompositeDecoder::Mode line_mode() const;
  [[nodiscard]] bool blink_phase() const;

  Kind kind_;
  ColorMonitor monitor_;
  std::vector<std::uint8_t> font_; // sixteen rows to a character
  std::span<const std::uint8_t> memory_;
  std::uint32_t memory_mask_;
  bool half_bandwidth_;
  devices::Crtc6845<JrVideo> crtc_;

  // The registers as written.
  std::uint8_t mode_register_ = 0;  // the Tandy's 3D8h
  std::uint8_t color_register_ = 0; // the Tandy's 3D9h
  std::uint8_t mode_control_1_ = 0; // the PCjr's gate array's 0
  std::uint8_t mode_control_2_ = 0; // and either's 3
  std::uint8_t palette_mask_ = 0;
  std::uint8_t border_ = 0;
  std::uint8_t index_ = 0;
  bool data_next_ = false; // the PCjr's one port takes an index and a value in turn
  std::array<std::uint8_t, 16> palette_{};
  std::uint8_t page_ = 0;
  std::uint8_t extended_page_ = 0;
  std::uint8_t extended_mode_ = 0;  // the later Tandys' gate array's 5
  std::uint8_t mode_selection_ = 0; // and its 8
  std::uint8_t crtc_index_ = 0;
  bool light_pen_latched_ = false;

  // What the registers come to.
  Format format_ = Format::kText;
  bool enabled_ = false;
  bool wide_band_ = false; // a character every 8 dots
  bool blinking_ = false;
  bool color_burst_ = false;
  bool cga_addressing_ = false;
  std::array<std::uint8_t, 4> cga_colors_{};
  std::uint32_t row_mask_ = 0;
  std::uint32_t base_mask_ = 0;
  std::uint32_t offset_mask_ = 0;
  int row_shift_ = 13;

  std::int64_t now_ = 0; // in dots
  std::int64_t character_start_ = 0;
  int character_width_ = 16;
  int drawn_ = 0;
  std::uint8_t even_byte_ = 0;
  std::uint8_t odd_byte_ = 0;
  std::array<std::uint8_t, 16> dots_{}; // the character on the beam, as numbers of palette registers

  int vsync_lines_ = 0;
  bool crtc_vsync_ = false;
  bool crtc_hsync_ = false;
  std::uint32_t blink_ = 0;
};

} // namespace vitrine::cores::ibmpc
