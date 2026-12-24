// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/z88/lcd.h"

#include <algorithm>
#include <cstddef>

namespace vitrine::cores::z88 {
namespace {

// The green glass and the blue-black dots of the machine in daylight.
constexpr std::uint32_t kClear = 0xFF8D9C80;
constexpr std::uint32_t kDark = 0xFF2B3247;
constexpr std::uint32_t kGrey = 0xFF667069;

// A character's second byte.
constexpr std::uint8_t kHires = 0x20;
constexpr std::uint8_t kReverse = 0x10;
constexpr std::uint8_t kFlash = 0x08;
constexpr std::uint8_t kGreyLevel = 0x04;
constexpr std::uint8_t kUnderline = 0x02;
constexpr std::uint8_t kCursor = kHires | kReverse | kFlash;
constexpr std::uint8_t kNull = kHires | kReverse | kGreyLevel;

constexpr std::uint32_t kRowBytes = 256;
constexpr int kCellHeight = 8;
constexpr unsigned kUserCharacters = 0x1C0;  // from here on the lores characters come from LORES0
constexpr unsigned kHiresRomCharacters = 0x300; // and the hires ones from HIRES1

std::uint8_t peek(const BankMap& banks, std::uint32_t address) {
  const std::uint8_t* bank = banks[(address >> 14) & 0xFF];
  return bank != nullptr ? bank[address & (kBankSize - 1)] : 0xFF;
}

} // namespace

Lcd::Lcd() : pixels_(static_cast<std::size_t>(kFullWidth) * kFullHeight, kClear) {}

void Lcd::draw(const Blink& blink, const BankMap& banks) {
  std::fill(pixels_.begin(), pixels_.end(), kClear);
  const auto files = blink.screen_files();
  if (!blink.lcd_on() || files.screen == 0) {
    return;
  }
  for (int row = 0; row < kHeight / kCellHeight; ++row) {
    draw_row(row, files, blink.flash(), banks);
  }
}

void Lcd::draw_row(int row, const Blink::ScreenFiles& files, bool flash, const BankMap& banks) {
  const std::uint32_t base = files.screen + static_cast<std::uint32_t>(row) * kRowBytes;
  int x = 0;
  for (std::uint32_t at = 0; at < kRowBytes && x < kWidth; at += 2) {
    const unsigned code = peek(banks, base + at);
    const std::uint8_t attributes = peek(banks, base + at + 1);
    if ((attributes & kNull) == kNull && (attributes & kFlash) == 0) {
      continue;
    }
    const bool cursor = (attributes & kCursor) == kCursor;
    const bool hires = (attributes & kHires) != 0 && !cursor;

    std::uint32_t glyph = 0;
    if (!hires) {
      const unsigned character = code | ((attributes & 1u) << 8);
      glyph = character >= kUserCharacters ? files.lores0 + (character - kUserCharacters) * kCellHeight
                                           : files.lores1 + character * kCellHeight;
    } else {
      const unsigned character = code | ((attributes & 3u) << 8);
      glyph = character >= kHiresRomCharacters ? files.hires1 + (character - kHiresRomCharacters) * kCellHeight
                                               : files.hires0 + character * kCellHeight;
    }

    const std::uint32_t shade = (attributes & kGreyLevel) != 0 ? kGrey : kDark;
    bool reverse = (attributes & kReverse) != 0;
    bool blank = false;
    if (cursor) {
      reverse = !flash;
    } else {
      blank = flash && (attributes & kFlash) != 0;
    }
    const std::uint32_t paper = reverse ? shade : kClear;
    const std::uint32_t ink = reverse ? kClear : shade;

    const int width = std::min(hires ? 8 : 6, kWidth - x);
    const int leftmost = hires ? 0x80 : 0x20;
    for (int line = 0; line < kCellHeight; ++line) {
      int dots = blank ? 0 : peek(banks, glyph + static_cast<std::uint32_t>(line));
      if (!hires && !blank && (attributes & kUnderline) != 0 && line == kCellHeight - 1) {
        dots = 0xFF;
      }
      const std::size_t y = static_cast<std::size_t>(kMargin + row * kCellHeight + line);
      auto* out = pixels_.data() + y * kFullWidth + kMargin + x;
      for (int dot = 0; dot < width; ++dot) {
        out[dot] = (dots & (leftmost >> dot)) != 0 ? ink : paper;
      }
    }
    x += hires ? 8 : 6;
  }
}

} // namespace vitrine::cores::z88
