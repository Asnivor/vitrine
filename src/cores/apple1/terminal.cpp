// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/apple1/terminal.h"

#include <algorithm>

namespace vitrine::cores::apple1 {
namespace {

constexpr std::uint8_t kReturn = 0x0D;
constexpr std::uint8_t kControls = 0x20;

// The six bits that are stored: ASCII without bit 5, and with bit 6 turned over in its place.
constexpr std::uint8_t font_number(std::uint8_t character) {
  return static_cast<std::uint8_t>((character & 0x1F) | (((character ^ 0x40) & 0x40) >> 1));
}
constexpr std::uint8_t stored(std::uint8_t character) {
  const std::uint8_t number = font_number(character);
  return static_cast<std::uint8_t>(number < 0x20 ? number | 0x40 : number);
}
constexpr std::uint8_t kBlank = ' ';
constexpr std::uint8_t kCursor = '@';
constexpr std::uint8_t kUnderline = '_';

} // namespace

void Terminal::power_on() {
  // Photographs and films of the real one show a screen of alternating "_" and "@", the latter blinking as cursors.
  for (std::size_t cell = 0; cell < cells_.size(); ++cell) {
    cells_[cell] = cell % 2 == 0 ? kUnderline : kCursor;
  }
  column_ = 0;
  row_ = 0;
}

void Terminal::clear() {
  cells_.fill(kBlank);
  column_ = 0;
  row_ = 0;
}

void Terminal::put(std::uint8_t character) {
  character &= 0x7F;
  if (character == kReturn) {
    new_line();
    return;
  }
  if (character < kControls) {
    return;
  }
  cells_[place(row_, column_)] = stored(character);
  if (++column_ == kColumns) {
    new_line();
  }
}

void Terminal::new_line() {
  column_ = 0;
  if (row_ + 1 < kRows) {
    ++row_;
    return;
  }
  std::copy(cells_.begin() + kColumns, cells_.end(), cells_.begin());
  std::fill(cells_.end() - kColumns, cells_.end(), kBlank);
}

void Terminal::draw(std::span<const std::uint8_t> font, bool cursor_lit, std::uint32_t ink, std::uint32_t paper,
                    std::uint32_t* pixels, int pitch) const {
  for (int line = 0; line < kPictureHeight; ++line) {
    const int row = line / kCellHeight;
    std::uint32_t* dots = pixels + static_cast<std::ptrdiff_t>(line) * pitch;
    for (int column = 0; column < kColumns; ++column) {
      const bool cursor = cursor_lit && row == row_ && column == column_;
      const std::uint8_t cell = font_number(cursor ? kCursor : cells_[place(row, column)]);
      const std::uint8_t pattern = font[static_cast<std::size_t>(cell * kCellHeight + line % kCellHeight)];
      for (int dot = 0; dot < kCellWidth; ++dot) {
        *dots++ = ((pattern >> (kCellWidth - 1 - dot)) & 1) != 0 ? ink : paper;
      }
    }
  }
}

void Terminal::sync_state(emu::StateArchive& archive) {
  archive.section("terminal", 1, [&] {
    archive.sync_array("cells", std::span(cells_));
    archive.sync("column", column_);
    archive.sync("row", row_);
    if (archive.is_reading() && (column_ < 0 || column_ >= kColumns || row_ < 0 || row_ >= kRows)) {
      throw emu::StateError("The Apple 1's screen is out of range");
    }
  });
}

} // namespace vitrine::cores::apple1
