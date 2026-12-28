// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Olivier Galibert
// Derived from: MAME @ db241df3f0 src/mame/misc/mindset.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/mindset/display.h"

#include <algorithm>
#include <cstddef>
#include <numeric>

namespace vitrine::cores::mindset {
namespace {

// The control register, port 8322h.
constexpr int kSecondBank = 0x4000;
constexpr int kIbmLayout = 0x2000;
constexpr int kRows400 = 0x0800;
constexpr int kLargePixels = 0x0100;
constexpr int kBankBytes = 16000;
constexpr int kIbmOddRows = 0x2000;

constexpr int kPictureWidth = 640;
constexpr int kPictureHeight = 400;
constexpr int kPictureRows = 200;

// What the display register, port 8320h, is when written, by the control register's low three bits.
enum Register : std::uint8_t { kScreenPosition = 0, kBorder = 1, kInterruptPosition = 2, kPalette = 4 };

constexpr std::uint16_t swapped(std::uint16_t value) { return static_cast<std::uint16_t>(value >> 8 | value << 8); }

} // namespace

Display::Display(std::span<const std::uint8_t> memory)
    : memory_(memory), picture_(static_cast<std::size_t>(kWidth) * kHeight, 0xFF000000) {}

void Display::reset() {
  palette_.fill(0xFF000000);
  control_ = 0;
  screen_position_ = 0;
  interrupt_position_ = 0;
  border_ = 0;
  blanking_ = false;
  at_position_ = false;
}

std::uint16_t Display::read_register() const {
  constexpr int kPixelAtInterrupt = 1;
  constexpr int kStatus = 5;
  switch (control_ >> 4 & 7) {
  case kPixelAtInterrupt: {
    const int x = (159 - (interrupt_position_ >> 8 & 0xFF)) * ((control_ & kLargePixels) != 0 ? 2 : 4);
    const int y = 199 - (interrupt_position_ & 0xFF);
    const Mode shown = mode();
    if (shown.bits == 0) {
      return 0;
    }
    const int row_bytes = kPictureWidth / shown.width * shown.bits / 8;
    const int row = shown.ibm ? (y & 1) * kIbmOddRows + (y >> 1) * row_bytes : y * row_bytes;
    const int address = row + x * shown.bits / 8;
    // The byte goes to the top half, shifted up by a pixel of four bits.
    return swapped(static_cast<std::uint16_t>((at(address) | at(address + 1) << 8) << 4));
  }
  case kStatus:
    return 0x0080; // the BIOS waits for it before it changes the palette
  default:
    return 0;
  }
}

void Display::write_register(std::uint16_t value) {
  switch (control_ & 7) {
  case kScreenPosition:
    screen_position_ = value;
    break;
  case kBorder:
    border_ = static_cast<std::uint8_t>(value >> 8 & 15);
    break;
  case kInterruptPosition:
    interrupt_position_ = value;
    break;
  case kPalette: {
    // Three bits a gun, in bytes the other way round, and the colour after it next.
    const std::uint32_t colours = swapped(value);
    const auto gun = [&](int shift) { return (0x49U * (colours >> shift & 7U)) >> 1; };
    palette_[border_] = 0xFF000000U | gun(0) << 16 | gun(3) << 8 | gun(6);
    border_ = static_cast<std::uint8_t>((border_ + 1) & 15);
    break;
  }
  default:
    break;
  }
}

Display::Mode Display::mode() const {
  Mode result;
  const bool large = (control_ & kLargePixels) != 0;
  const int order = control_ >> 9 & 3; // pixels in a byte: 2, 4 or 8 large ones
  result.width = large ? 2 : 1;
  result.rows_400 = (control_ & kRows400) != 0;
  result.ibm = (control_ & kIbmLayout) != 0;
  if (result.ibm) {
    result.rows_400 = false;
    result.bits = large ? 2 : 1;
  } else if (large) {
    result.bits = order == 3 ? 0 : 4 >> order;
  } else if (result.rows_400) {
    result.bits = 1;
  } else {
    result.bits = order >= 2 ? 0 : 2 >> order;
  }
  if (result.rows_400 && large && result.bits == 1) {
    result.bits = 0;
  }
  // Fewer bits than four are spread over the palette's number.
  if (result.bits == 4) {
    std::iota(result.pens.begin(), result.pens.end(), std::uint8_t{0});
  } else if (result.bits == 2) {
    result.pens = large ? std::array<std::uint8_t, 16>{0, 1, 4, 5} : std::array<std::uint8_t, 16>{0, 4, 8, 12};
  } else {
    const bool native_large = large && !result.ibm;
    result.pens = native_large ? std::array<std::uint8_t, 16>{0, 1} : std::array<std::uint8_t, 16>{0, 4};
  }
  return result;
}

int Display::top_row() const { return (screen_position_ >> 12 & 15) * (kHeight - kPictureHeight) / 15; }

// The line at whose start the interrupt comes: a place in the line's right half is nearer the next one's.
int Display::position_line() const {
  const int x = 159 - (interrupt_position_ >> 8 & 0xFF);
  const int y = 199 - (interrupt_position_ & 0xFF);
  const int line = kFirstLine + top_row() / kRowsPerLine + y + (x >= 80 ? 1 : 0);
  return std::clamp(line, 0, kLines - 1);
}

std::uint8_t Display::at(int address) const {
  const int bank = (control_ & kSecondBank) != 0 ? kBankBytes : 0;
  return memory_[static_cast<std::size_t>(address + bank) % memory_.size()];
}

void Display::run_to(std::int64_t clock) {
  while (next_line_ <= clock) {
    blanking_ = line_ < 2;
    at_position_ = line_ == position_line();
    const int row = (line_ - kFirstLine) * kRowsPerLine;
    if (row >= 0 && row < kHeight) {
      const Mode shown = mode();
      draw_row(row, shown);
      draw_row(row + 1, shown);
    }
    ++line_;
    if (line_ == kLines) {
      line_ = 0;
      frame_start_ += kFrameClocks;
    }
    next_line_ = frame_start_ + std::int64_t{line_} * kFrameClocks * 2 / 525;
  }
}

void Display::draw_row(int row, const Mode& shown) {
  const auto line = std::span(picture_).subspan(static_cast<std::size_t>(row) * kWidth, kWidth);
  std::ranges::fill(line, palette_[border_]);
  const int y = row - top_row();
  if (y < 0 || y >= kPictureHeight) {
    return;
  }
  const int left = (screen_position_ >> 8 & 15) * (kWidth - kPictureWidth) / 15;
  const auto dots = line.subspan(static_cast<std::size_t>(left), kPictureWidth);
  if (shown.bits == 0) {
    std::ranges::fill(dots, 0xFF000000);
    return;
  }
  const int source = shown.rows_400 ? y : y / kRowsPerLine;
  const int row_bytes = kPictureWidth / shown.width * shown.bits / 8;
  int address = shown.ibm ? (source & 1) * kIbmOddRows + (source >> 1) * row_bytes : source * row_bytes;
  std::size_t dot = 0;
  for (int byte = 0; byte < row_bytes; ++byte) {
    const int value = at(address++);
    for (int shift = 8 - shown.bits; shift >= 0; shift -= shown.bits) {
      const int pixel = value >> shift & ((1 << shown.bits) - 1);
      const std::uint32_t colour = palette_[shown.pens[static_cast<std::size_t>(pixel)]];
      for (int i = 0; i < shown.width; ++i) {
        dots[dot++] = colour;
      }
    }
  }
}

void Display::sync_state(emu::StateArchive& archive) {
  archive.section("display", 1, [&] {
    archive.sync_array("palette", std::span(palette_));
    archive.sync("control", control_);
    archive.sync("screen_position", screen_position_);
    archive.sync("interrupt_position", interrupt_position_);
    archive.sync("border", border_);
    archive.sync("blanking", blanking_);
    archive.sync("at_position", at_position_);
    archive.sync("line", line_);
    archive.sync("frame_start", frame_start_);
    archive.sync("next_line", next_line_);
    archive.sync_array("picture", std::span(picture_));
  });
}

} // namespace vitrine::cores::mindset
