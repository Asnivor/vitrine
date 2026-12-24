// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::apple1 {

// The Apple 1's other half: a terminal that shares nothing with the computer but the PIA. Its screen of 40 by 24
// characters goes round in shift registers with the picture, so a character can only be written when the beam comes to
// the cursor: one a frame, 60 a second. It has no other control than the carriage return, and nothing moves the cursor
// back.
class Terminal {
public:
  static constexpr int kColumns = 40;
  static constexpr int kRows = 24;
  static constexpr int kCellWidth = 7;
  static constexpr int kCellHeight = 8;
  static constexpr int kPictureWidth = kColumns * kCellWidth;
  static constexpr int kPictureHeight = kRows * kCellHeight;
  static constexpr std::size_t kFontSize = 512;

  // What the shift registers hold when the power comes on: the screen before CLEAR SCREEN is pressed.
  void power_on();
  void clear();
  // Writes a character at the cursor.
  void put(std::uint8_t character);
  [[nodiscard]] int cursor_column() const { return column_; }
  [[nodiscard]] int cursor_row() const { return row_; }
  // The screen's characters, row by row, as ASCII: the six bits that the shift registers hold can't tell a lower case
  // letter from its capital.
  [[nodiscard]] std::span<std::uint8_t> cells() { return cells_; }

  // Draws the picture's 280x192 dots; `font` is the Signetics 2513's 64 characters of eight rows.
  void draw(std::span<const std::uint8_t> font, bool cursor_lit, std::uint32_t ink, std::uint32_t paper,
            std::uint32_t* pixels, int pitch) const;

  void sync_state(emu::StateArchive& archive);

private:
  void new_line();
  [[nodiscard]] static std::size_t place(int row, int column) {
    return static_cast<std::size_t>(row) * kColumns + static_cast<std::size_t>(column);
  }

  std::array<std::uint8_t, static_cast<std::size_t>(kColumns) * kRows> cells_{};
  int column_ = 0;
  int row_ = 0;
};

} // namespace vitrine::cores::apple1
