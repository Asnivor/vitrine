// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/samsung/spc1500.cpp (BSD-3-Clause, copyright-holder Miso Kim)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later.

#pragma once

#include "devices/video/crtc6845/crtc6845.h"
#include "emu/core.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::spc1000 {

// The SPC-1500's picture: a 6845, 2K of characters with 2K of attributes, three planes of 16K, 256 characters a program
// defines in colour, and the ROMs whose three parts of a syllable make the Korean characters.
class Spc1500Video {
  friend class devices::Crtc6845<Spc1500Video>;

public:
  // The clock is 42.95 MHz. A line of the 200-line picture has 912 dots of three ticks.
  static constexpr int kTicksPerDot = 3;
  static constexpr int kFrameTicks = 262 * 912 * kTicksPerDot;
  // With the switch for 400 lines the dots are two ticks, and BASIC sets 448 lines of 944.
  static constexpr int kFineTicksPerDot = 2;
  static constexpr int kFineFrameTicks = 448 * 944 * kFineTicksPerDot;

  static constexpr std::size_t kFontSize = 0x8000; // the characters' ROM, then the three of the Korean parts

  Spc1500Video(std::vector<std::uint8_t> font, bool fine);

  void power_on(std::int64_t now);
  void run_to(std::int64_t now);
  [[nodiscard]] emu::VideoView view() const;

  void set_narrow(bool narrow) { narrow_ = narrow; } // 80 columns
  [[nodiscard]] bool vsync() const { return crtc_.vsync(); }
  // A vertical pulse has begun since the last call.
  [[nodiscard]] bool take_field() {
    const bool field = field_;
    field_ = false;
    return field;
  }

  // Ports &2000 to &FFFF, and all of them while the write goes to several planes at once.
  [[nodiscard]] std::uint8_t read(std::uint16_t port) const { return memory_[index(port)]; }
  void write(std::uint16_t port, std::uint8_t value) { memory_[index(port)] = value; }
  void write_planes(std::uint16_t port, std::uint8_t value);

  void write_palette(std::size_t plane, std::uint8_t value) { palette_[plane] = value; }
  void write_priority(std::uint8_t value) { priority_ = value; }
  // `port` is &14 to &17: the character ROM, then the defined characters' blue, red and green.
  [[nodiscard]] std::uint8_t read_pattern(std::size_t port);
  void write_pattern(std::size_t port, std::uint8_t value);
  void write_crtc(bool data, std::uint8_t value);

  [[nodiscard]] std::span<std::uint8_t> memory() { return memory_; }
  [[nodiscard]] std::span<std::uint8_t> patterns() { return patterns_; }

  void sync_state(emu::StateArchive& archive);

private:
  using Crtc = devices::Crtc6845<Spc1500Video>;
  static constexpr int kWidth = 712;
  static constexpr int kLines = 240;
  static constexpr int kFineLines = 436;

  static std::size_t index(std::uint16_t port);
  std::uint8_t pattern_character();
  void draw();
  [[nodiscard]] std::uint8_t colour(std::uint8_t code) const;
  [[nodiscard]] std::uint8_t korean_half(std::size_t cell, std::size_t row) const;

  // ---- the 6845's host ----
  void crtc_hsync_on();
  void crtc_hsync_off() {}
  void crtc_vsync_on();
  void crtc_vsync_off() {}
  void crtc_hsync_final_character() {}
  [[nodiscard]] int crtc_split_address(int, int) { return -1; }
  [[nodiscard]] bool crtc_has_split() const { return false; }

  Crtc crtc_;
  std::vector<std::uint8_t> font_;
  std::vector<std::uint8_t> memory_;   // attributes, characters, then the three planes
  std::vector<std::uint8_t> patterns_; // the defined characters, 2K for each colour
  std::vector<std::uint32_t> picture_;
  std::vector<std::uint32_t> shown_;
  bool fine_;
  bool narrow_ = false;
  bool field_ = false;
  bool second_half_ = false; // of a Korean character
  std::int64_t next_character_ = 0;
  int beam_dot_ = 0;
  int beam_line_ = 0;
  std::array<std::uint8_t, 3> palette_{};
  std::uint8_t priority_ = 0;
  std::uint8_t crtc_index_ = 0;
  std::uint8_t last_row_ = 0; // register 9
  std::uint8_t pattern_character_ = 0;
  std::uint8_t pattern_attribute_ = 0;
  std::array<std::uint8_t, 3> pattern_row_{};
};

} // namespace vitrine::cores::spc1000
