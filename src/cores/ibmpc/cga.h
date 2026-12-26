// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright 2022-2026 Daniel Balsom
// Derived from: MartyPC core/src/devices/cga @ 05c0d08 (github.com/dbalsom/martypc): the wait states' table, when a
//   mode change takes effect, the card's own sync pulses, snow, and the palettes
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

// The Color/Graphics Monitor Adapter: a Motorola 6845, 16 KB, a character generator and two registers of logic. The
// picture is drawn a character at a time as the CRTC moves on, so whatever a program changes in the middle of a line or
// frame shows from there on.
//
// Dots are the 14.31818 MHz crystal's; a character is 8 of them in 80 columns and 16 otherwise. Characters start at a
// multiple of 16 counted from power-on (8 in 80 columns), and the CPU's place in that count decides its wait states.
class Cga {
public:
  using Output = ColorMonitor::Output;

  static constexpr std::uint32_t kMemoryBytes = 0x4000;
  // What another maker's board has otherwise.
  struct Variant {
    std::uint32_t memory_bytes = kMemoryBytes; // a power of two
    std::size_t font = 0x1800;                 // in the ROM: the thick one, which IBM's card is strapped for
    int first_line = ColorMonitor::kFirstLine; // the first shown, counted from the vertical sync
    int sync_dots = 16; // the CRTC's sync pulses are passed on at multiples of this: on IBM's card with wide characters
    // The characters are in memory, which the last port lets the processor have in the display's place (the ES-1841).
    bool character_memory = false;
  };

  Cga(Output output, std::span<const std::uint8_t> font) : Cga(output, font, Variant{}) {}
  Cga(Output output, std::span<const std::uint8_t> font, const Variant& variant);

  void reset();
  void run_to(std::int64_t time);

  // Ports 3D0h to 3DFh, by the low four bits. Run to the time of the access first.
  std::uint8_t read_port(int port);
  void write_port(int port, std::uint8_t value);
  [[nodiscard]] std::uint8_t peek_port(int port) const;

  std::uint8_t read_memory(std::uint32_t address, std::int64_t time);
  void write_memory(std::uint32_t address, std::uint8_t value, std::int64_t time);
  // How long the card holds the CPU for, in dots, given the start of its bus cycle.
  [[nodiscard]] static int wait_dots(std::int64_t cycle_start);

  [[nodiscard]] std::uint32_t fields() const { return monitor_.fields(); }
  [[nodiscard]] emu::VideoView video() const { return monitor_.video(); }
  std::span<std::uint8_t> memory() { return memory_; }
  [[nodiscard]] std::uint8_t peek_memory(std::uint32_t address) const {
    return characters_open() ? font_[address & (font_.size() - 1)] : memory_[address & (memory_.size() - 1)];
  }
  void set_light_pen(bool level);
  // Whether the display finds the colour burst in 80 columns wherever the sync pulse leaves it.
  void set_text_burst(bool found) { text_burst_ = found; }
  // A later adapter that is only like this one, whose memory has time for both. Fixed per instance.
  void set_no_snow() { snows_ = false; }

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
  [[nodiscard]] bool text_80() const { return (mode_ & 0x01) != 0; }
  [[nodiscard]] bool graphics() const { return (mode_ & 0x02) != 0; }
  [[nodiscard]] bool enabled() const { return (mode_ & 0x08) != 0; }
  [[nodiscard]] bool high_resolution() const { return (mode_ & 0x10) != 0; }
  [[nodiscard]] bool characters_open() const { return (character_register_ & 1) != 0; }
  void apply_mode();
  void update_colors();
  void draw_to(int dot);
  void draw_text(int from, int to, std::uint8_t* line) const;
  void draw_graphics(int from, int to, std::uint8_t* line) const;
  void next_character();
  void fetch();
  void update_syncs();
  [[nodiscard]] CompositeDecoder::Mode line_mode() const;

  ColorMonitor monitor_;
  bool text_burst_ = true; // not state
  std::int64_t sync_mask_; // not state
  bool snows_ = true;
  bool character_memory_;               // fixed
  std::uint8_t character_register_ = 0; // its lowest bit gives the processor the characters
  std::vector<std::uint8_t> font_;
  std::vector<std::uint8_t> memory_;
  devices::Crtc6845<Cga> crtc_;

  std::uint8_t mode_register_ = 0; // as written
  std::uint8_t mode_ = 0;          // as in force
  std::uint8_t color_register_ = 0;
  bool mode_pending_ = false;
  bool light_pen_latched_ = false;
  bool light_pen_level_ = false;

  std::int64_t now_ = 0; // in dots
  std::int64_t character_start_ = 0;
  int character_width_ = 16;
  int drawn_ = 0; // dots of this character already on the screen
  std::uint8_t character_ = 0;
  std::uint8_t attribute_ = 0;

  // Snow: the CPU's last access to the memory since the last character, which the display then shows.
  bool snow_ = false;
  std::uint8_t snow_character_ = 0;
  std::uint8_t snow_attribute_ = 0;

  std::array<std::uint8_t, 4> palette_{};
  std::uint8_t background_ = 0; // the colour select register's colour
  std::uint8_t overscan_ = 0;

  int vsync_lines_ = 0;
  bool crtc_vsync_ = false;
  bool crtc_hsync_ = false;
  std::uint32_t blink_ = 0;
};

} // namespace vitrine::cores::ibmpc
