// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:David Viens
// Derived from: MAME @ db241df3f0 src/mame/unisonic/gic.cpp (the screen's layout, the clocks and the sound)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew.

#include "devices/video/ay38800/ay38800.h"

namespace vitrine::devices {
namespace {

// The colours that the Intellivision's STIC, from the same maker, has under these names.
constexpr std::uint32_t kBlack = 0xFF000000u;
constexpr std::uint32_t kRed = 0xFFFF3D10u;
constexpr std::uint32_t kGreen = 0xFF00A756u;
constexpr std::uint32_t kWhite = 0xFFFFFCFFu;

constexpr int kCharacterWidth = 6;
constexpr int kCharacterHeight = 8; // rows, of two lines each
constexpr int kLinesPerRow = 2;
constexpr std::uint8_t kCharacterMask = 0x3F;

// On the left there are twelve lines of six characters. On the right there are six of thirteen places, twice as high
// and with three more dots between the characters.
constexpr int kLeft = 3 * kCharacterWidth;
constexpr int kTop = 10;
constexpr int kTextLines = 12;
constexpr int kTextColumns = 6;
constexpr int kTableLeft = kLeft + kTextColumns * kCharacterWidth + 1;
constexpr std::size_t kTable = 0x48;
constexpr int kTableLines = 6;
constexpr int kTableColumns = 13;
constexpr int kPlaceWidth = kCharacterWidth + 3;

// What a place on the table is, in its byte's upper two bits.
constexpr int kText = 0;
constexpr int kCard = 1;
constexpr int kBlock = 3;
constexpr std::uint8_t kRedCard = 0x10;

constexpr int kSpace = 0;
constexpr int kSuits = 0x1C;
constexpr int kValues = 0x30;

constexpr std::size_t kSoundByte = 0x96;

} // namespace

void Ay38800::put(int x, int y, std::uint32_t colour) {
  for (int line = 0; line < kLinesPerRow; ++line) {
    pixels_[static_cast<std::size_t>((y * kLinesPerRow + line) * kWidth + x)] = colour;
  }
}

// One half of a place on the table.
void Ay38800::draw_cell(int x, int y, int code, std::uint32_t paper) {
  for (int row = 0; row < kCharacterHeight; ++row) {
    const unsigned dots = characters_[static_cast<std::size_t>(code * kCharacterHeight + row)];
    for (int column = 0; column < kPlaceWidth; ++column) {
      const int dot = column - 1;
      const bool ink = dot >= 0 && dot < kCharacterWidth && ((dots >> (kCharacterWidth - 1 - dot)) & 1) != 0;
      put(x + column, y + row, ink ? kWhite : paper);
    }
  }
}

void Ay38800::draw(std::span<const std::uint8_t, kRamSize> ram) {
  pixels_.fill(kGreen);
  std::size_t address = 0;
  for (int line = 0; line < kTextLines; ++line) {
    for (int column = 0; column < kTextColumns; ++column) {
      const int code = ram[address++] & kCharacterMask;
      for (int row = 0; row < kCharacterHeight; ++row) {
        const unsigned dots = characters_[static_cast<std::size_t>(code * kCharacterHeight + row)];
        for (int dot = 0; dot < kCharacterWidth; ++dot) {
          if (((dots >> (kCharacterWidth - 1 - dot)) & 1) != 0) {
            put(kLeft + column * kCharacterWidth + dot, kTop + line * kCharacterHeight + row, kWhite);
          }
        }
      }
    }
  }

  address = kTable;
  for (int line = 0; line < kTableLines; ++line) {
    for (int column = 0; column < kTableColumns; ++column) {
      const std::uint8_t value = ram[address++];
      const int x = kTableLeft + column * kPlaceWidth;
      const int upper = kTop + 2 * line * kCharacterHeight;
      const int lower = upper + kCharacterHeight;
      switch (value >> 6) {
      case kText:
        draw_cell(x, lower, value, kGreen);
        break;
      case kCard: {
        const std::uint32_t paper = (value & kRedCard) != 0 ? kRed : kBlack;
        draw_cell(x, upper, kValues + (value & 0x0F), paper);
        draw_cell(x, lower, kSuits + ((value >> 4) & 3), paper);
        break;
      }
      case kBlock:
        draw_cell(x, upper, kSpace, kWhite);
        draw_cell(x, lower, kSpace, kWhite);
        break;
      default: // nothing is known to use it
        break;
      }
    }
  }
}

bool Ay38800::step_sound(std::span<const std::uint8_t, kRamSize> ram) {
  const int half_period = ram[kSoundByte] * 2;
  if (half_period == 0) {
    count_ = 0;
    high_ = false;
  } else if (++count_ >= half_period) {
    count_ = 0;
    high_ = !high_;
  }
  return high_;
}

void Ay38800::sync_state(emu::StateArchive& archive) {
  archive.section("AY-3-8800", 1, [&] {
    archive.sync_array("pixels", std::span(pixels_));
    archive.sync("count", count_);
    archive.sync("high", high_);
  });
}

} // namespace vitrine::devices
