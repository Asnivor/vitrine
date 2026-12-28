// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/video/msm6255.cpp (BSD-3-Clause, copyright-holders Curt Coder)

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// OKI's MSM6255, which refreshes a dot-matrix LCD whose upper and lower halves are driven together. This class holds
// its registers and gives the picture they and the memory make. README.md says what isn't modelled.
class Msm6255 {
public:
  enum Register : std::uint8_t {
    kMode,        // write only
    kPitch,       // dots of a character across (bits 0-2) and down (4-7), each less one
    kAcross,      // bytes of a line, less one
    kDown,        // the lines of one half (or its rows of text), less one; write only
    kCursorShape, // the cursor's first (bits 4-7) and last line
    kStartLow,
    kStartHigh,
    kCursorLow,
    kCursorHigh,
    kRegisters,
  };
  static constexpr std::uint8_t kGraphics = 0x01; // of the mode register
  static constexpr std::uint8_t kDisplayOn = 0x08;
  static constexpr std::uint8_t kCursorBlinks = 0x10;
  static constexpr std::uint8_t kCursorOn = 0x20;
  static constexpr std::uint8_t kFastBlink = 0x40;

  void reset();
  void write_index(std::uint8_t value) { index_ = value & 0x0F; }
  void write_data(std::uint8_t value);
  [[nodiscard]] std::uint8_t read_index() const { return index_; }
  [[nodiscard]] std::uint8_t read_data() const;
  [[nodiscard]] std::uint8_t reg(Register which) const { return registers_[which]; }

  [[nodiscard]] bool display_on() const { return (registers_[kMode] & kDisplayOn) != 0; }
  [[nodiscard]] int dots_per_byte() const { return (registers_[kPitch] & 7) + 1; }
  [[nodiscard]] int bytes_per_line() const { return (registers_[kAcross] & 0x7F) + 1; }
  [[nodiscard]] int lines() const;

  // One line of the picture, a byte to a dot: 1 for a dark one. `memory` is what the chip's address lines reach, whose
  // size is a power of two: a byte for each address in graphics, and in text each character's lines, sixteen apart.
  // Dots the chip doesn't drive are clear.
  void draw_line(int line, std::span<const std::uint8_t> memory, std::span<std::uint8_t> dots) const;

  // Once a frame, for the cursor's blinking.
  void end_frame();

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] bool graphics() const { return (registers_[kMode] & kGraphics) != 0; }
  [[nodiscard]] int rows_of_character() const { return (registers_[kPitch] >> 4) + 1; }

  std::uint8_t index_ = 0;
  std::array<std::uint8_t, kRegisters> registers_{};
  std::uint8_t frames_ = 0; // since the cursor last changed
  bool cursor_shown_ = true;
};

} // namespace vitrine::devices
