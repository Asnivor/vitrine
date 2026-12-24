// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::cores {

// A 6845's registers and what they say of its picture, for the text screens of machines that draw a whole frame at
// once. (Machines whose programs change the registers within a frame have devices/video/crtc6845.) Times are in
// characters from the first of the picture.
class TextCrtc {
public:
  enum Register : std::size_t {
    kHorizontalTotal = 0,
    kColumns = 1,
    kHorizontalSync = 2,
    kSyncWidths = 3,
    kVerticalTotal = 4,
    kVerticalAdjust = 5,
    kRows = 6,
    kVerticalSync = 7,
    kInterlace = 8,
    kLastLine = 9,
    kCursorStart = 10,
    kCursorEnd = 11,
    kStartHigh = 12,
    kStartLow = 13,
    kCursorHigh = 14,
    kCursorLow = 15,
  };
  using Values = std::array<std::uint8_t, 16>;

  void reset() { load({}); }
  // Every register at once, as if a program had written them.
  void load(const Values& values);
  void select(std::uint8_t value) { selected_ = value & 0x1F; }
  void write(std::uint8_t value);
  // The register's data: only the cursor's address can be read.
  [[nodiscard]] std::uint8_t read() const;

  [[nodiscard]] int columns() const { return registers_[kColumns]; }
  [[nodiscard]] int rows() const { return registers_[kRows]; }
  [[nodiscard]] int lines() const { return registers_[kLastLine] + 1; } // of a row
  [[nodiscard]] int start() const { return registers_[kStartHigh] << 8 | registers_[kStartLow]; }
  [[nodiscard]] int line_length() const { return registers_[kHorizontalTotal] + 1; }
  [[nodiscard]] int frame_lines() const {
    return (registers_[kVerticalTotal] + 1) * lines() + registers_[kVerticalAdjust];
  }

  // The cursor's address, or -1 while it is off or in the dark half of its blink.
  [[nodiscard]] int cursor() const;
  [[nodiscard]] bool cursor_on_line(int line) const {
    return line >= (registers_[kCursorStart] & 0x1F) && line <= registers_[kCursorEnd];
  }

  // The display enable output, `time` characters into a frame, and how many characters more it stays on (0: it is off).
  [[nodiscard]] int display_left(std::int64_t time) const;
  [[nodiscard]] bool displaying(std::int64_t time) const { return display_left(time) > 0; }
  // The first line of the vertical sync.
  [[nodiscard]] int sync_line() const { return registers_[kVerticalSync] * lines(); }

  void end_frame() { ++frame_; }
  void sync_state(emu::StateArchive& archive);

private:
  Values registers_{};
  std::uint8_t selected_ = 0;
  std::uint32_t frame_ = 0; // for the cursor's blink
};

} // namespace vitrine::cores
