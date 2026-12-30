// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) Curt Coder
// Derived from: MAME @ db241df3f0 src/mame/luxor/abc80_v.cpp (the counters, the addressing and the attributes)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/abc80/video.h"

#include <utility>

namespace vitrine::cores::abc80 {
namespace {

// The horizontal PROM (K5)
constexpr std::uint8_t kDataColumn = 0x02;
constexpr std::uint8_t kLineEnd = 0x04;
constexpr std::uint8_t kRowStart = 0x08; // the column counter's clock
// The vertical PROM (K2)
constexpr std::uint8_t kDataRow = 0x02;
constexpr std::uint8_t kRowEnd = 0x04;      // the row counter's clock
constexpr std::uint8_t kFrameActive = 0x08; // low: the row counter is held at 0
// The attribute PROM (J3)
constexpr std::uint8_t kShown = 0x01;
constexpr std::uint8_t kToGraphics = 0x02;
constexpr std::uint8_t kToText = 0x04;
constexpr std::uint8_t kBlocks = 0x08; // the character has a block picture

constexpr std::uint8_t kCursor = 0x80;
constexpr std::uint8_t kCharacterMask = 0x7F;
constexpr int kGeneratorRows = 10;
constexpr int kLastGeneratorRow = 8;
constexpr int kBlinkFrames = 16;
constexpr int kWideFirstCell = 30; // the wide picture's column counter starts after it
constexpr std::uint32_t kBlack = 0xFF000000U;

} // namespace

Video::Video(Roms roms, std::span<const std::uint8_t> memory)
    : roms_(std::move(roms)), memory_(memory), card_(memory.size() > 0x400), width_(card_ ? kWidth * 2 : kWidth),
      pixels_(static_cast<std::size_t>(width_) * static_cast<std::size_t>(kHeight), kBlack) {}

void Video::power_on() {
  wide_ = card_;
  latch_ = 0;
  graphics_ = false;
  column_ = 0;
  row_ = 0;
  blink_ = 0;
}

void Video::begin_frame() {
  line_ = 0;
  cell_ = 0;
  blink_ = (blink_ + 1) % (2 * kBlinkFrames);
}

void Video::run_to(int line, int position) {
  while (line_ < line || (line_ == line && cell_ < (wide_ ? position * 2 : position))) {
    if (line_ >= kLines) {
      return;
    }
    const std::uint8_t vertical = roms_.vertical[static_cast<std::size_t>(line_)];
    if (cell_ == 0 && (vertical & kFrameActive) == 0) {
      row_ = 0;
    }
    const std::uint8_t horizontal = roms_.horizontal[static_cast<std::size_t>(wide_ ? cell_ / 2 : cell_)];
    if ((horizontal & kLineEnd) != 0) {
      column_ = 0;
      graphics_ = false;
    }
    draw_cell(cell_, (horizontal & kDataColumn) != 0 && (vertical & kDataRow) != 0);
    if ((horizontal & kRowStart) != 0 && (!wide_ || cell_ > kWideFirstCell)) {
      ++column_;
    }
    ++cell_;
    if (cell_ >= (wide_ ? kCells * 2 : kCells)) {
      if ((vertical & kRowEnd) != 0) {
        ++row_;
      }
      cell_ = 0;
      ++line_;
    }
  }
}

// Rows 0 to 7, 8 to 15 and 16 to 23 are interleaved in memory, 40 (80) bytes each in every 128 (256).
std::size_t Video::address() const {
  const int third = ((row_ >> 1) & 0x0C) | ((row_ >> 3) & 0x03);
  if (wide_) {
    const int block = (((column_ >> 4) & 0x07) + third) & 0x0F;
    return static_cast<std::size_t>(((row_ & 0x07) << 8) | (block << 4) | (column_ & 0x0F));
  }
  const int block = (((column_ >> 3) & 0x07) + third) & 0x0F;
  const int within = ((row_ & 0x07) << 7) | (block << 3) | (column_ & 0x07);
  return static_cast<std::size_t>(card_ ? 0x400 | within : within);
}

void Video::draw_cell(int cell, bool data_row) {
  const int scan = roms_.line[static_cast<std::size_t>(line_)] & 0x0F;
  const auto character = static_cast<std::uint8_t>(latch_ & kCharacterMask);
  const std::uint8_t attribute = roms_.attribute[static_cast<std::size_t>((data_row ? 0x80 : 0) | character)];
  const bool to_text = (attribute & kToText) != 0;
  const bool to_graphics = (attribute & kToGraphics) != 0;
  if (to_text && to_graphics) {
    graphics_ = !graphics_;
  } else if (to_graphics) {
    graphics_ = true;
  } else if (to_text) {
    graphics_ = false;
  }

  std::uint8_t dots = 0;
  if (graphics_ && (attribute & kBlocks) != 0) {
    const int first_bit = scan < 3 ? 0 : (scan < 7 ? 2 : 4);
    const int second_bit = first_bit == 4 ? 6 : first_bit + 1;
    dots = static_cast<std::uint8_t>((((character >> first_bit) & 1) != 0 ? 0xE0 : 0) |
                                     (((character >> second_bit) & 1) != 0 ? 0x1C : 0));
  } else if (scan <= kLastGeneratorRow) {
    dots = roms_.characters[static_cast<std::size_t>(character * kGeneratorRows + scan)];
  }
  if ((attribute & kShown) == 0) {
    dots = 0;
  } else if ((latch_ & kCursor) != 0 && blink_ < kBlinkFrames) {
    dots = static_cast<std::uint8_t>(~dots);
  }
  put_cell(cell, dots);
  latch_ = memory_[address()];
}

void Video::put_cell(int cell, std::uint8_t dots) {
  const int y = line_ - kTopLines;
  if (y < 0) {
    return;
  }
  // With the card fitted every line has twice the dots; a 40-column cell then draws each of its own twice.
  const int repeat = card_ && !wide_ ? 2 : 1;
  const int left = card_ ? kLeftDots * 2 : kLeftDots;
  std::uint32_t* row = pixels_.data() + static_cast<std::ptrdiff_t>(y) * width_;
  for (int dot = 0; dot < kCellDots * repeat; ++dot) {
    const int x = cell * kCellDots * repeat + dot - left;
    if (x >= 0 && x < width_) {
      row[x] = ((dots << (dot / repeat)) & 0x80) != 0 ? colour_ : kBlack;
    }
  }
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("video", 1, [&] {
    archive.sync("wide", wide_);
    archive.sync("line", line_);
    archive.sync("cell", cell_);
    archive.sync("column", column_);
    archive.sync("row", row_);
    archive.sync("latch", latch_);
    archive.sync("graphics", graphics_);
    archive.sync("blink", blink_);
  });
}

} // namespace vitrine::cores::abc80
