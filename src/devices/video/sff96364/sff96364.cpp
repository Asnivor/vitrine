// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/video/ef9364.cpp, BSD-3-Clause, Copyright Jean-Francois DEL NERO

#include "devices/video/sff96364/sff96364.h"

#include <algorithm>

namespace vitrine::devices {
namespace {

constexpr int kCursorFields = 13; // it is on for so many, then off

} // namespace

void Sff96364::power_on() {
  std::ranges::fill(text_, kSpace);
  column_ = 0;
  row_ = 0;
  top_ = 0;
  fields_ = 0;
  cursor_shown_ = false;
}

void Sff96364::erase(int row, int first_column) {
  for (int column = first_column; column < kColumns; ++column) {
    text_[address(row, column)] = kSpace;
  }
}

void Sff96364::line_feed() {
  if (row_ + 1 < kRows) {
    ++row_;
    return;
  }
  top_ = (top_ + 1) % kRows;
  erase(kRows - 1, 0);
}

void Sff96364::strobe(Command command, bool write, std::uint8_t character) {
  switch (command) {
  case kErasePage:
    std::ranges::fill(text_, kSpace);
    column_ = 0;
    row_ = 0;
    top_ = 0;
    break;
  case kEraseToEnd:
    erase(row_, column_);
    column_ = 0;
    break;
  case kLineFeed:
    line_feed();
    break;
  case kNothing:
    break;
  case kLeft:
    column_ = std::max(column_ - 1, 0);
    break;
  case kEraseRow:
    erase(row_, 0);
    break;
  case kUp:
    row_ = std::max(row_ - 1, 0);
    break;
  case kRight:
    if (write) {
      text_[address(row_, column_)] = character;
    }
    if (++column_ == kColumns) {
      column_ = 0;
      line_feed();
    }
    break;
  }
}

void Sff96364::end_field() {
  if (++fields_ == kCursorFields) {
    fields_ = 0;
    cursor_shown_ = !cursor_shown_;
  }
}

void Sff96364::sync_state(emu::StateArchive& archive) {
  archive.section("sff96364", 1, [&] {
    archive.sync("column", column_);
    archive.sync("row", row_);
    archive.sync("top", top_);
    archive.sync("fields", fields_);
    archive.sync("cursor_shown", cursor_shown_);
  });
}

} // namespace vitrine::devices
