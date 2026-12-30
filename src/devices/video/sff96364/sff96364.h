// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/video/ef9364.cpp, BSD-3-Clause, Copyright Jean-Francois DEL NERO

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// The Thomson-CSF SF.F96364, later the EF9364: a television typewriter's controller, for 16 rows of 64 characters.
// It has no registers: a program gives it a character or one of eight cursor commands and a strobe. The text is in
// RAM of the machine's own, one page of 1K, which some computers can also reach directly.
//
// The chip scrolls by moving the place in the RAM where the picture starts, so what is in the RAM stays where it was. It
// takes up to 8.3 ms for a command that erases a row and 132 ms for a page (its data sheet), and programs wait that
// long; here a command is done at once.
class Sff96364 {
public:
  static constexpr int kColumns = 64;
  static constexpr int kRows = 16;
  static constexpr int kRowLines = 12; // the characters are of eight lines, and four are blank
  static constexpr std::size_t kPage = std::size_t{kColumns} * kRows;
  static constexpr std::uint8_t kSpace = 0x20;

  enum Command : std::uint8_t {
    kErasePage = 0, // and the cursor goes to the first place
    kEraseToEnd = 1, // of the row, and the cursor goes to its start
    kLineFeed = 2,
    kNothing = 3,
    kLeft = 4,
    kEraseRow = 5,
    kUp = 6,
    kRight = 7
  };

  explicit Sff96364(std::span<std::uint8_t, kPage> text) : text_(text) {}

  void power_on();
  // A strobe with the three command lines, `write` whether the character goes into the text first.
  void strobe(Command command, bool write, std::uint8_t character);
  // Once a field, for the cursor's blinking.
  void end_field();

  // Where a place on the screen is in the RAM.
  [[nodiscard]] std::size_t address(int row, int column) const {
    return static_cast<std::size_t>((row + top_) % kRows * kColumns + column);
  }
  [[nodiscard]] bool cursor_at(int row, int column) const {
    return cursor_shown_ && row == row_ && column == column_;
  }
  [[nodiscard]] int column() const { return column_; }
  [[nodiscard]] int row() const { return row_; }

  void sync_state(emu::StateArchive& archive);

private:
  void erase(int row, int first_column);
  void line_feed();

  std::span<std::uint8_t, kPage> text_;
  int column_ = 0;
  int row_ = 0;
  int top_ = 0; // the first row's place in the RAM
  int fields_ = 0;
  bool cursor_shown_ = false;
};

} // namespace vitrine::devices
