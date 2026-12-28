// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Wilbert Pol
// Derived from: MAME @ db241df3f0
//               src/devices/bus/isa/cga.cpp (github.com/mamedev/mame), `isa8_cga_m24_device`: the second mode
//   register, what it does to the graphics modes' addresses, and the status register
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/ibmpc/time.h"
#include "devices/video/crtc6845/crtc6845.h"
#include "emu/state_archive.h"
#include "emu/types.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::ibmpc {

// The Olivetti M24's display adapter, which is the AT&T 6300's: a CGA to programs, with 32 KB and twice the lines. Text
// has characters of 16 lines, the CGA's graphics show each line twice, and a mode of its own has 640 by 400 dots.
//
// A PROM between the bus and the 6845 turns the numbers that a program has for a CGA into the ones that this monitor
// needs, 116 characters by 432 lines, and so gives the display its timing: 25.9 kHz and 59.9 Hz from 24 MHz.
class M24Video {
public:
  static constexpr int kWidth = 688;
  static constexpr int kHeight = 416;
  static constexpr std::size_t kPromBytes = 0x1000;
  static constexpr std::size_t kFontBytes = 0x1000;

  // `roms` is the character generator and then the PROM.
  explicit M24Video(std::span<const std::uint8_t> roms);

  void reset();
  void run_to(std::int64_t time);
  // About when the next line is over.
  [[nodiscard]] static constexpr std::int64_t line_ticks() { return kLineDots * kM24DotTicks; }

  // Ports 3D0h to 3DFh, by the low four bits. Run to the time of the access first.
  std::uint8_t read_port(int port);
  void write_port(int port, std::uint8_t value);

  [[nodiscard]] std::uint8_t read_memory(std::uint32_t address) const { return memory_[address & 0x7FFF]; }
  void write_memory(std::uint32_t address, std::uint8_t value) { memory_[address & 0x7FFF] = value; }

  [[nodiscard]] std::uint32_t fields() const { return fields_; }
  [[nodiscard]] emu::VideoView video() const;
  [[nodiscard]] std::span<std::uint8_t> memory() { return memory_; }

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
  static constexpr int kLineDots = 928;
  static constexpr int kScreenDots = 1200;
  static constexpr int kScreenLines = 520;

  [[nodiscard]] bool text_80() const { return (mode_ & 0x03) == 0x01; }
  [[nodiscard]] bool graphics() const { return (mode_ & 0x02) != 0; }
  [[nodiscard]] bool fine() const { return (mode_two_ & 0x01) != 0; }
  void update_colors();
  void next_character();
  void end_line();
  void end_field();
  void draw_character();
  void draw_text(std::uint8_t* line) const;

  std::vector<std::uint8_t> font_;
  std::vector<std::uint8_t> prom_;
  std::vector<std::uint8_t> memory_;
  devices::Crtc6845<M24Video> crtc_;
  std::uint8_t mode_ = 0;
  std::uint8_t mode_two_ = 0;
  std::uint8_t color_ = 0;
  std::array<std::uint8_t, 4> palette_{};

  std::int64_t character_start_ = 0; // in dots
  int character_width_ = 16;
  int beam_x_ = 0;
  int beam_y_ = 0;
  bool hsync_ = false;
  bool vsync_ = false;
  std::uint32_t fields_ = 0;
  std::vector<std::uint8_t> screen_;
  std::vector<std::uint32_t> pixels_;
};

} // namespace vitrine::cores::ibmpc
