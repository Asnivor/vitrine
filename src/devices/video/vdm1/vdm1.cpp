// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/vdm1/vdm1.h"

#include <stdexcept>
#include <string_view>

namespace vitrine::devices {
namespace {

// The character generator's codes whose tails hang three lines lower: , ; g j p q y
constexpr std::string_view kDescenders = ",;gjpqy";
constexpr int kDescent = 3;
constexpr int kGlyphLines = 9;
constexpr std::uint32_t kBlinkFrames = 16; // on, then as long off: about twice a second

} // namespace

void Vdm1::set_font(std::span<const std::uint8_t> font) {
  if (font.size() != kFontSize) {
    throw std::invalid_argument("The VDM-1's character generator has 2048 bytes");
  }
  font_.assign(font.begin(), font.end());
}

// The nine dots of a character's scan line, the leftmost in bit 8. The first dot of a cell is always dark.
std::uint16_t Vdm1::dots(std::uint8_t character, int line) const {
  constexpr std::uint8_t kSpace = 0x20;
  if (switches_.blank_controls && character < kSpace) {
    return 0;
  }
  const bool low = kDescenders.find(static_cast<char>(character)) != std::string_view::npos;
  const int row = line - 1 - (low ? kDescent : 0);
  if (row < 0 || row >= kGlyphLines) {
    return 0;
  }
  constexpr std::size_t kBytesPerGlyph = 16;
  return font_[character * kBytesPerGlyph + static_cast<std::size_t>(row)];
}

void Vdm1::draw_line(int line, std::uint32_t ink, std::uint32_t paper, std::uint32_t* out) const {
  constexpr std::uint8_t kHighBit = 0x80;
  constexpr std::uint16_t kAllDots = 0x1FF;
  constexpr std::uint16_t kFirstDot = 0x100;
  const int row = line / kCellHeight;
  const int first_row = scroll_ & 0x0F;
  const int dark_rows = scroll_ >> 4;
  const bool cursor_on = switches_.cursor == Cursor::Solid ||
                         (switches_.cursor == Cursor::Blinking && frame_ / kBlinkFrames % 2 == 0);
  const std::size_t text = static_cast<std::size_t>((first_row + row) % kRows) * kColumns;
  for (std::size_t column = 0; column < kColumns; ++column) {
    std::uint16_t pattern = 0;
    if (row >= dark_rows) {
      const std::uint8_t character = memory_[text + column];
      pattern = dots(character & 0x7F, line % kCellHeight);
      if ((character & kHighBit) != 0 && cursor_on) {
        pattern ^= kAllDots;
      }
    }
    if (switches_.reversed) {
      pattern ^= kAllDots;
    }
    for (int dot = 0; dot < kCellWidth; ++dot) {
      *out = (pattern & (kFirstDot >> dot)) != 0 ? ink : paper;
      ++out;
    }
  }
}

void Vdm1::sync_state(emu::StateArchive& archive) {
  archive.section("vdm1", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync("scroll", scroll_);
    archive.sync("frame", frame_);
  });
}

} // namespace vitrine::devices
