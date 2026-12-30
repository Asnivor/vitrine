// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Sandro Ronco
// Derived from: MAME @ db241df3f0 src/devices/video/sed1520.cpp and sed1520.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/video/sed1520/sed1520.h"

#include <span>

namespace vitrine::devices {

void Sed1520::reset() {
  page_ = kPages - 1;
  column_ = 0;
  kept_column_ = 0;
  start_line_ = 0;
  latch_ = 0;
  on_ = false;
  reversed_ = false;
  modifying_ = false;
  static_ = false;
}

void Sed1520::write_command(std::uint8_t value) {
  if (value < 0x80) {
    column_ = value;
  } else if ((value & 0xE0) == 0xC0) {
    start_line_ = value & 0x1F;
  } else if ((value & 0xFC) == 0xB8) {
    page_ = value & 0x03;
  } else {
    const bool on = (value & 1) != 0;
    switch (value) {
    case 0xA0:
    case 0xA1:
      reversed_ = on;
      break;
    case 0xA4:
    case 0xA5:
      static_ = on;
      break;
    case 0xAE:
    case 0xAF:
      on_ = on;
      break;
    case 0xE0:
      modifying_ = true;
      kept_column_ = column_;
      break;
    case 0xEE:
      modifying_ = false;
      column_ = kept_column_;
      break;
    case 0xE2:
      start_line_ = 0;
      column_ = 0;
      page_ = kPages - 1;
      break;
    default: // the duty, and codes without a command
      break;
    }
  }
}

void Sed1520::write_data(std::uint8_t value) {
  latch_ = value;
  if (column_ < kColumns) { // it stops at the end
    memory_[place()] = value;
    ++column_;
  }
}

std::uint8_t Sed1520::status() const {
  constexpr int kNormal = 0x40;
  constexpr int kOff = 0x20;
  return static_cast<std::uint8_t>((reversed_ ? 0 : kNormal) | (on_ ? 0 : kOff));
}

std::uint8_t Sed1520::read_data() {
  const std::uint8_t value = latch_;
  latch_ = 0;
  if (column_ < kColumns) {
    latch_ = memory_[place()];
    if (!modifying_) {
      ++column_;
    }
  }
  return value;
}

bool Sed1520::lit(int column, int row) const {
  if (!on_) {
    return false;
  }
  if (static_) {
    return true;
  }
  const int line = (row + start_line_) % kRows;
  return (memory_[static_cast<std::size_t>(line / 8 * kColumns + column)] >> (line % 8) & 1) != 0;
}

void Sed1520::sync_state(emu::StateArchive& archive) {
  archive.section("sed1520", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync("page", page_);
    archive.sync("column", column_);
    archive.sync("kept_column", kept_column_);
    archive.sync("start_line", start_line_);
    archive.sync("latch", latch_);
    archive.sync("on", on_);
    archive.sync("reversed", reversed_);
    archive.sync("modifying", modifying_);
    archive.sync("static", static_);
  });
}

} // namespace vitrine::devices
