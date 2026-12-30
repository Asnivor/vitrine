// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/devices/video/hd44102.cpp and hd44102.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/video/hd44102/hd44102.h"

#include <span>

namespace vitrine::devices {

void Hd44102::reset() {
  memory_.fill(0);
  status_ = kOff | kUp;
  output_ = 0;
  first_page_ = 0;
  page_ = 0;
  column_ = 0;
}

void Hd44102::write_control(std::uint8_t value) {
  constexpr int kStartPage = 0x3E;
  switch (value) {
  case 0x38: status_ |= kOff; return;
  case 0x39: status_ &= static_cast<std::uint8_t>(~kOff); return;
  case 0x3A: status_ &= static_cast<std::uint8_t>(~kUp); return;
  case 0x3B: status_ |= kUp; return;
  default: break;
  }
  const int page = value >> 6;
  const int column = value & 0x3F;
  if (column == kStartPage) {
    first_page_ = page;
  } else if (column < kColumns) {
    page_ = page;
    column_ = column;
  }
}

void Hd44102::advance() {
  if ((status_ & kUp) != 0) {
    column_ = column_ + 1 == kColumns ? 0 : column_ + 1;
  } else {
    column_ = column_ == 0 ? kColumns - 1 : column_ - 1;
  }
}

std::uint8_t Hd44102::read_data() {
  const std::uint8_t value = output_;
  output_ = at_address();
  advance();
  return value;
}

void Hd44102::write_data(std::uint8_t value) {
  at_address() = value;
  advance();
}

bool Hd44102::lit(int column, int row) const {
  const int at = (row + first_page_ * 8) % kRows;
  return display_on() && ((memory_[static_cast<std::size_t>(at / 8 * kColumns + column)] >> (at % 8)) & 1) != 0;
}

void Hd44102::sync_state(emu::StateArchive& archive) {
  archive.section("hd44102", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync("status", status_);
    archive.sync("output", output_);
    archive.sync("first_page", first_page_);
    archive.sync("page", page_);
    archive.sync("column", column_);
  });
}

} // namespace vitrine::devices
