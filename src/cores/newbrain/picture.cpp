// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The logic is that of the circuit diagram as MAME's NewBrain has it (src/mame/newbury/newbrain_v.cpp, BSD-3-Clause,
// Curt Coder), and of the measurements of github.com/shaeon/newbrain (GPL-3.0-or-later, Shaeon).

#include "cores/newbrain/picture.h"

#include <algorithm>
#include <cstddef>

namespace vitrine::cores::newbrain {
namespace {

constexpr std::uint32_t kBlack = 0xFF000000;
constexpr std::uint32_t kWhite = 0xFFFFFFFF;

constexpr std::uint16_t kRamMask = 0x7FFF;
constexpr int kShortLines = 8;
constexpr int kTallLines = 10;
constexpr int kNarrowShare = 10; // a narrow picture leaves a tenth free on each side

// In the character ROM the lowest bit of the first two lines marks a tail: they are drawn below the other six.
constexpr std::uint8_t kTailMark = 0x01;

void put_dots(std::uint32_t* out, std::uint8_t dots, int dot_width, bool reversed) {
  for (int dot = 0; dot < 8; ++dot) {
    const bool lit = ((dots >> (7 - dot)) & 1) != 0;
    std::fill_n(out + static_cast<std::ptrdiff_t>(dot) * dot_width, dot_width, lit != reversed ? kWhite : kBlack);
  }
}

std::uint8_t mirrored(std::uint8_t value) {
  int out = 0;
  for (int bit = 0; bit < 8; ++bit) {
    out = out * 2 + ((value >> bit) & 1);
  }
  return static_cast<std::uint8_t>(out);
}

} // namespace

void Picture::begin(std::uint16_t address) {
  row_address_ = address;
  address_ = address;
  row_line_ = 0;
  last_ = true;
  before_last_ = true;
  text_ = true;
}

std::uint8_t Picture::character_dots(std::uint8_t character, std::uint8_t mode) const {
  const bool is_short = (mode & kShort) != 0;
  const bool control = (character & 0x60) == 0; // the first 32 characters of either half have no tails
  const bool below = (row_line_ & 0x08) != 0;   // the last two lines of ten
  const int line = below && control ? 7 : row_line_ & 0x07;
  const bool other_set = (character & 0x80) != 0 && (mode & kFullSet) != 0;
  const std::size_t at =
      (is_short ? 0x800u : 0u) | static_cast<std::size_t>(line << 8) | (other_set ? 0x80u : 0u) | (character & 0x7Fu);
  const std::uint8_t dots = character_rom_[at];
  if (is_short || control) {
    return dots;
  }
  const bool tail = (dots & kTailMark) != 0;
  if (row_line_ < 2 || below) {
    return tail == below ? static_cast<std::uint8_t>(dots & ~kTailMark) : std::uint8_t{0};
  }
  return dots;
}

int Picture::draw_line(std::span<const std::uint8_t> ram, std::uint8_t mode, std::span<std::uint32_t, kDots> out) {
  std::ranges::fill(out, (mode & kReversed) != 0 ? kWhite : kBlack); // the whole field turns over
  const bool wide = (mode & kWide) != 0;
  const int columns = wide ? 80 : 40;
  const int dot_width = wide ? 1 : 2;
  const int margin = (mode & kNarrow) != 0 ? columns / kNarrowShare : 0;
  if (!text_) {
    text_ = before_last_;
  }
  const bool graphics_line = !last_ && !text_;
  if (!graphics_line) {
    address_ = row_address_;
  }
  int bytes = 0;
  for (int column = 0; column < columns; ++column) {
    const bool inside = column >= margin && column < columns - margin;
    if (!text_ && last_) {
      break; // the end of the row, or of the picture
    }
    const bool reads = graphics_line ? inside : column < columns - margin || last_ || text_;
    std::uint8_t value = 0;
    if (reads) {
      value = ram[address_ & kRamMask];
      ++address_;
      ++bytes;
    }
    if (text_) {
      text_ = before_last_;
      before_last_ = last_;
      last_ = value != 0;
    }
    std::uint32_t* const cell = out.data() + static_cast<std::ptrdiff_t>(column) * 8 * dot_width;
    if (!last_ && !text_) {
      if (inside) {
        put_dots(cell, mirrored(value), dot_width, (mode & kReversed) != 0);
      }
    } else if (text_) {
      const bool reversed_character = (value & 0x80) != 0 && (mode & kFullSet) == 0;
      put_dots(cell, character_dots(value, mode), dot_width, reversed_character != ((mode & kReversed) != 0));
    }
  }
  if (!graphics_line) {
    ++row_line_;
    if (row_line_ == ((mode & kShort) != 0 ? kShortLines : kTallLines)) {
      row_line_ = 0;
      row_address_ = static_cast<std::uint16_t>(row_address_ + (wide ? 128 : 64));
    }
  }
  return bytes;
}

void Picture::sync_state(emu::StateArchive& archive) {
  archive.section("picture", 1, [&] {
    archive.sync("row_address", row_address_);
    archive.sync("address", address_);
    archive.sync("row_line", row_line_);
    archive.sync("last", last_);
    archive.sync("before_last", before_last_);
    archive.sync("text", text_);
  });
}

} // namespace vitrine::cores::newbrain
