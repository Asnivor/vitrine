// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Andrei I. Holub
// Derived from: MAME @ db241df3f0 src/mame/sinclair/sprinter.cpp (the picture's squares, palettes and interrupts)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/sprinter/video.h"

#include <algorithm>

namespace vitrine::cores::sprinter {
namespace {

// A square's first byte.
constexpr std::uint8_t kCharacters = 0x10;    // characters, not dots
constexpr std::uint8_t kWide = 0x20;          // 320 dots across: characters twice as wide, dots of 256 colours
constexpr std::uint8_t kSpecial = 0xE0;       // all three: the border, or with the next bits nothing
constexpr std::uint8_t kBlank = 0xFC;
constexpr std::uint8_t kGameScrolls = 0x04;   // in the game configuration: the fourth byte has a new scroll
constexpr std::uint8_t kLowResolution = 0x04; // the third byte's: a quarter of a square, twice as large

constexpr int kCharacterPalettes = 0x400; // four: paper and ink, and the two again while they flash
constexpr int kInk = 0x100;
constexpr int kFlashed = 0x200;

constexpr std::uint32_t kLowest = 0x3FF; // of an address: the place in its line
constexpr std::uint32_t kPaletteColumn = 0x3E0;

} // namespace

Video::Video()
    : memory_(kMemorySize), pixels_(static_cast<std::size_t>(kWidth) * static_cast<std::size_t>(kHeight), 0xFF000000U) {
  power_on();
}

void Video::power_on() {
  std::ranges::fill(memory_, std::uint8_t{0});
  colours_.fill(0xFF000000U);
  lines_ = kLongLines;
  border_ = 0;
  screen_ = 0;
  second_characters_ = false;
  shift_x_ = 0;
  shift_y_ = 0;
  game_ = false;
  interrupts_known_ = false;
}

void Video::begin_frame(std::uint64_t frame, bool draw) {
  flash_ = (frame & 0x10) != 0;
  draw_ = draw;
  drawn_ = 0;
  scroll_x_ = 0;
  scroll_y_ = 0;
  game_square_ = kNoSquare;
}

void Video::set_lines(int lines) {
  lines_ = lines;
  interrupts_known_ = false;
}

void Video::set_game_configuration(bool on) { game_ = on; }

void Video::set_screen(std::uint8_t value) {
  screen_ = value;
  interrupts_known_ = false;
}

void Video::set_position(std::uint8_t value) {
  shift_x_ = (7 - (value & 0x0F)) * 2;
  shift_y_ = 7 - (value >> 4);
}

void Video::write(std::uint32_t address, std::uint8_t value) {
  address &= kMemorySize - 1;
  const std::uint8_t before = memory_[address];
  memory_[address] = value;
  const std::uint32_t place = address & kLowest;
  if (place >= kPaletteColumn) {
    set_colour(address);
  } else if (place >= 0x300 && place < 0x3A0 && (address & 0x403) == 0x400 && before != value &&
             ((before & kBlank) == kBlank || (value & kBlank) == kBlank)) {
    interrupts_known_ = false;
  }
}

void Video::set_colour(std::uint32_t address) {
  const std::size_t pen = (address >> 2 & 7) * 256 + (address >> 10);
  const std::uint32_t red = address & ~std::uint32_t{3};
  colours_[pen] = 0xFF000000U | static_cast<std::uint32_t>(memory_[red]) << 16 |
                  static_cast<std::uint32_t>(memory_[red + 1]) << 8 | memory_[red + 2];
}

// ---- interrupts ----

void Video::find_interrupts() {
  // The rows and columns are the beam's: two rows and six columns pass before the picture's first square.
  constexpr int kRowsBefore = 2;
  constexpr int kColumnsBefore = 6;
  const int rows = lines_ / kSquareLines;
  interrupt_count_ = 0;
  for (int row = 0; row < rows; ++row) {
    bool asked = false;
    for (int column = 0; column < kColumns; ++column) {
      const std::uint8_t mode =
          byte(square((column + kColumns - kColumnsBefore) % kColumns, (row + rows - kRowsBefore) % rows));
      if ((mode & 0xFD) == 0xFD) {
        asked = true;
      } else if (asked) {
        const int dots = (row * kSquareLines + kSquareLines - 1) * kLineDots + column * kSquareDots;
        interrupts_[interrupt_count_] = dots * kDotClocks;
        ++interrupt_count_;
        asked = false;
      }
    }
  }
  interrupts_known_ = true;
}

int Video::next_interrupt(int clocks) {
  if (!interrupts_known_) {
    find_interrupts();
  }
  const auto end = interrupts_.begin() + static_cast<std::ptrdiff_t>(interrupt_count_);
  const auto next = std::upper_bound(interrupts_.begin(), end, clocks);
  return next == end ? kNoInterrupt : *next;
}

// ---- the picture ----

void Video::run_until(int clocks) {
  const int target = std::min(clocks / kDotClocks, lines_ * kLineDots);
  while (drawn_ < target) {
    const int line = drawn_ / kLineDots;
    const int from = drawn_ % kLineDots;
    const int to = std::min(kLineDots, from + target - drawn_);
    if (draw_) {
      if (game_) {
        draw_game_line(line, from, to);
      } else if (line < kHeight && from < kWidth) {
        draw_line(line, from, std::min(to, kWidth));
      }
    }
    drawn_ += to - from;
  }
}

void Video::draw_line(int line, int from, int to) {
  const int y = (lines_ + line - kBorderTop - shift_y_) % lines_;
  std::uint32_t* row = pixels_.data() + static_cast<std::ptrdiff_t>(line) * kWidth;
  while (from < to) {
    const int x = (kLineDots + from - kBorderLeft - shift_x_) % kLineDots;
    const int first = x % kSquareDots;
    const int count = std::min(to - from, kSquareDots - first);
    const std::uint32_t mode = square(x / kSquareDots, y / kSquareLines);
    if ((byte(mode) & kCharacters) != 0) {
      draw_characters(mode, y % kSquareLines, first, count, row + from);
    } else {
      draw_dots(mode, y % kSquareLines, first, count, row + from);
    }
    from += count;
  }
}

void Video::draw_dots(std::uint32_t mode, int line_in_square, int first, int count, std::uint32_t* out) const {
  const std::uint8_t kind = byte(mode);
  const std::uint8_t place = byte(mode + 1);
  const std::uint8_t part = byte(mode + 2);
  const std::uint32_t* palette = colours_.data() + static_cast<std::ptrdiff_t>(kind >> 6) * 256;
  const bool low = (part & kLowResolution) != 0;
  std::uint32_t x = static_cast<std::uint32_t>((kind & 0x0F) << 6 | (place & 7) << 3);
  std::uint32_t y = place & 0xF8U;
  if (low) {
    x += (part & 1) != 0 ? 4 : 0;
    y += (part & 2) != 0 ? 4 : 0;
  }
  const int halving = low ? 1 : 0;
  const std::uint32_t line = (y + static_cast<std::uint32_t>(line_in_square >> halving)) * kStride + x;
  for (int dot = first; dot < first + count; ++dot) {
    const std::uint8_t value = byte(line + static_cast<std::uint32_t>(dot >> (1 + halving)));
    if ((kind & kWide) != 0) {
      *out = palette[value];
    } else {
      *out = palette[(dot & 1) != 0 ? value & 0x0F : value >> 4];
    }
    ++out;
  }
}

void Video::draw_characters(std::uint32_t mode, int line_in_square, int first, int count, std::uint32_t* out) const {
  // Two characters, the right one's bytes a line further on, unless they are wide.
  const bool pair = (byte(mode) & kWide) == 0;
  const std::uint32_t bank = second_characters_ ? 0x20 : 0;
  for (int dot = first; dot < first + count;) {
    const bool right = pair && dot >= 8;
    const int end = pair && !right ? std::min(first + count, 8) : first + count;
    const std::uint32_t at = right ? mode + kStride : mode;
    const std::uint8_t kind = byte(at);
    const std::uint32_t group = static_cast<std::uint32_t>(kind & 0x0F) << 6 | bank;
    int paper = kCharacterPalettes;
    std::uint8_t shape = 0;
    if ((kind & kSpecial) == kSpecial) {
      if ((kind & 0x0C) != 0x0C) {
        paper += border_ * 9; // as an attribute with paper and ink alike
      }
    } else {
      paper += byte(byte(at + 2) * kStride + (group | 0x18 | kind >> 6)) + (flash_ ? kFlashed : 0);
      shape = byte(byte(at + 1) * kStride +
                   (group | static_cast<std::uint32_t>(kind >> 6) << 3 | static_cast<std::uint32_t>(line_in_square)));
    }
    const int widening = (kind & kWide) != 0 ? 1 : 0;
    for (; dot < end; ++dot) {
      const bool ink = (shape << ((dot >> widening) & 7) & 0x80) != 0;
      *out = colours_[static_cast<std::size_t>(paper + (ink ? kInk : 0))];
      ++out;
    }
  }
}

// A square that says so has a scroll of its own, which holds from there on, and through the lines that follow, until
// another gives a new one.
void Video::draw_game_line(int line, int from, int to) {
  if (from == 0) {
    game_square_ = kNoSquare;
  }
  std::uint32_t* row =
      line < kHeight ? pixels_.data() + static_cast<std::ptrdiff_t>(line) * kWidth : nullptr;
  const int left = kLineDots + kLineDots - kBorderLeft - shift_x_;
  const int top = lines_ + lines_ - kBorderTop - shift_y_;
  const auto take_scroll = [this] {
    if (game_square_ != kNoSquare && (byte(game_square_) & kGameScrolls) != 0) {
      const std::uint8_t scroll = byte(game_square_ + 3);
      scroll_x_ = scroll & 0x0F;
      scroll_y_ = scroll >> 4;
    }
  };
  for (int dot = from; dot < to; ++dot) {
    if ((left + dot) % kSquareDots == 0) {
      take_scroll();
    }
    const int x = (left + dot + scroll_x_ * 2) % kLineDots;
    const int y = (top + line + scroll_y_) % lines_;
    if (game_square_ == kNoSquare) {
      game_square_ = square(x / kSquareDots, y / kSquareLines);
    }
    if (row != nullptr && dot < kWidth) {
      const std::uint8_t kind = byte(game_square_);
      if ((kind & kSpecial) == kSpecial) {
        row[dot] = colours_[static_cast<std::size_t>(kCharacterPalettes + ((kind & 0x0C) == 0x0C ? 0 : border_ * 9))];
      } else {
        const std::uint32_t place = static_cast<std::uint32_t>(kind & 3) << 8 | byte(game_square_ + 1);
        const std::uint32_t shape_line = byte(game_square_ + 2) + static_cast<std::uint32_t>(y % kSquareLines);
        const std::uint8_t value = byte(shape_line * kStride + place + static_cast<std::uint32_t>(x % kSquareDots / 2));
        row[dot] = colours_[static_cast<std::size_t>((kind >> 6) * 256 + value)];
      }
    }
    if (x % kSquareDots == kSquareDots - 1) {
      take_scroll();
      game_square_ = kNoSquare;
    }
  }
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("sprinter_video", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync("lines", lines_);
    archive.sync("border", border_);
    archive.sync("screen", screen_);
    archive.sync("second_characters", second_characters_);
    archive.sync("shift_x", shift_x_);
    archive.sync("shift_y", shift_y_);
    archive.sync("game", game_);
  });
  if (archive.is_reading()) {
    // A colour never written is black, and so is one of zeros.
    for (std::uint32_t colour = 0; colour < 256; ++colour) {
      for (std::uint32_t palette = 0; palette < 8; ++palette) {
        set_colour(colour * kStride + kPaletteColumn + palette * 4);
      }
    }
    interrupts_known_ = false;
  }
}

} // namespace vitrine::cores::sprinter
