// SPDX-License-Identifier: GPL-3.0-or-later AND MIT AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: BizHawk A7800Hawk/Maria.cs, MAME @ db241df3f0 src/mame/atari/maria.cpp (see maria.h)

#include "devices/video/maria/maria.h"

namespace vitrine::devices {

void Maria::reset() {
  registers_.fill(0);
  registers_[kStatus] = 0x80;
  line_ = 0;
  zones_ = list_ = 0;
  offset_ = holes_ = 0;
  wide_ = interrupt_ = false;
  cells_ = {};
  filled_ = mode_ = 0;
  drawn_ = 0;
}

void Maria::write(std::uint8_t reg, std::uint8_t value) {
  reg &= 0x1F;
  if (reg != kStatus) {
    registers_[reg] = value;
  }
}

std::uint8_t Maria::read(std::uint8_t reg) const { return registers_[reg & 0x1F]; }

bool Maria::next_line(int lines) {
  drawn_ = 0;
  cells_[filled_ ^ 1U].fill(0); // shown, and empty for what comes
  filled_ ^= 1;
  line_ = line_ + 1 < lines ? line_ + 1 : 0;
  registers_[kStatus] = line_ < kBlankLines ? 0x80 : 0;
  return line_ == 0;
}

// A cell has a palette's three bits over the two of a dot, or, where cells have four bits of their own, one bit of the
// palette. It is clear by its lower two alone.
void Maria::put_cell(std::uint8_t place, unsigned cell) {
  constexpr std::uint8_t kSolid = 0x04; // the bit of the control that puts down what is clear too
  if (place < kCells && ((cell & 3) != 0 || (registers_[kControl] & kSolid) != 0)) {
    cells_[filled_][place] = static_cast<std::uint8_t>(cell);
  }
}

std::uint8_t Maria::put(std::uint8_t place, std::uint8_t palette, std::uint8_t data) {
  if (wide_) {
    const unsigned upper = (palette & 4U) << 2;
    put_cell(place++, upper | (data & 0x0CU) | data >> 6);
    put_cell(place++, upper | (data & 0x03U) << 2 | (data >> 4 & 3U));
    return place;
  }
  for (int shift = 6; shift >= 0; shift -= 2) {
    put_cell(place++, static_cast<unsigned>(palette) << 2 | (data >> shift & 3U));
  }
  return place;
}

std::uint8_t Maria::colour(int dot) const {
  constexpr int kFiner = 2; // the two modes with 320 dots
  const unsigned cell = cells_[filled_ ^ 1U][static_cast<std::size_t>(dot / 2)];
  const bool second = dot % 2 != 0;
  unsigned pen = cell;
  if (mode_ == kFiner) {
    pen = second ? (cell & 0x10) | (cell & 1) << 1 | (cell >> 2 & 1) : (cell & 0x12) | (cell >> 3 & 1);
  } else if (mode_ > kFiner) {
    pen = second ? (cell & 0x1C) | (cell & 1) << 1 : cell & 0x1E;
  }
  return registers_[(pen & 3) != 0 ? pen : 0];
}

void Maria::draw(int clock, std::span<std::uint8_t> row, std::span<std::uint8_t> last) {
  constexpr int kLeft = kFirstDot - kBorder;
  constexpr int kEnd = kFirstDot + kDots;
  constexpr int kLineOver = kEnd - kLineClocks; // the right border goes on into the next line
  const std::uint8_t kept = (registers_[kControl] & 0x80) != 0 ? 0x0F : 0xFF; // without the colour's signal
  const auto border = static_cast<std::uint8_t>((registers_[kControl] & 0x08) != 0 ? 0 : registers_[0] & kept);
  for (; drawn_ < std::min(clock, kLineOver + kBorder); ++drawn_) {
    if (!last.empty()) {
      last[static_cast<std::size_t>(kBorder + kDots + drawn_ - kLineOver)] = border;
    }
  }
  drawn_ = std::max(drawn_, std::min(clock, kLeft));
  for (; drawn_ < clock; ++drawn_) {
    const int dot = drawn_ - kFirstDot;
    if (dot == 0) {
      mode_ = registers_[kControl] & 3;
    }
    if (!row.empty()) {
      row[static_cast<std::size_t>(drawn_ - kLeft)] =
          dot < 0 || dot >= kDots ? border : static_cast<std::uint8_t>(colour(dot) & kept);
    }
  }
}

void Maria::sync_state(emu::StateArchive& archive) {
  archive.section("maria", 1, [&] {
    archive.sync_array("registers", std::span(registers_));
    archive.sync("line", line_);
    archive.sync("zones", zones_);
    archive.sync("list", list_);
    archive.sync("offset", offset_);
    archive.sync("holes", holes_);
    archive.sync("wide", wide_);
    archive.sync("interrupt", interrupt_);
    archive.sync_array("cells0", std::span(cells_[0]));
    archive.sync_array("cells1", std::span(cells_[1]));
    archive.sync("filled", filled_);
    archive.sync("mode", mode_);
    archive.sync("drawn", drawn_);
  });
  filled_ &= 1;
  mode_ &= 3;
}

} // namespace vitrine::devices
