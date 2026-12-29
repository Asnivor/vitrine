// SPDX-License-Identifier: LGPL-3.0-or-later
// Copyright (C) UKNCBTL contributors
// Derived from: UKNCBTL @ 0c3e44a468
//               emulator/Emulator.cpp (Emulator_PrepareScreenRGB32) and ScreenView.cpp (the colours)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/uknc/display.h"

namespace vitrine::cores::uknc {
namespace {

constexpr std::uint16_t kListStart = 0000270;
constexpr int kColours = 8;

std::uint16_t word_at(std::span<const std::uint8_t> plane, std::uint16_t address) {
  const std::size_t even = address & 0xFFFEu;
  return static_cast<std::uint16_t>(plane[even] | (plane[even + 1] << 8));
}

} // namespace

std::uint32_t Display::rgb(int code) {
  constexpr std::uint32_t kBright = 0xFF;
  constexpr std::uint32_t kPlain = 0x80;
  constexpr std::uint32_t kDim = 0x20;
  const std::uint32_t level = (code & 8) != 0 ? kBright : kPlain;
  std::uint32_t value = 0xFF000000u;
  for (int gun = 0; gun < 3; ++gun) { // blue, green, red
    if (((code >> gun) & 1) != 0) {
      value |= (level - (((code >> (4 + gun)) & 1) != 0 ? kDim : 0)) << (8 * gun);
    }
  }
  return value;
}

std::uint32_t Display::grey(std::uint32_t colour) {
  const std::uint32_t level = (((colour >> 16) & 0xFF) * 77 + ((colour >> 8) & 0xFF) * 150 + (colour & 0xFF) * 29) >> 8;
  return 0xFF000000u | (level << 16) | (level << 8) | level;
}

void Display::start_frame() {
  entry_ = kListStart;
  long_entry_ = false;
  has_palette_ = false;
  scale_ = 0;
  dimmed_ = 0;
  palette_ = 0;
  cursor_on_ = false;
}

void Display::line(std::span<const std::uint8_t> plane0, std::span<const std::uint8_t> planes12, bool colour,
                   std::uint32_t* out) {
  const auto next = [&] {
    const std::uint16_t word = word_at(plane0, entry_);
    entry_ = static_cast<std::uint16_t>(entry_ + 2);
    return word;
  };
  if (long_entry_) {
    const std::uint16_t first = next();
    const std::uint16_t second = next();
    if (has_palette_) {
      palette_ = first | (std::uint32_t{second} << 16);
    } else {
      scale_ = static_cast<std::uint8_t>((second >> 4) & 3);
      dimmed_ = static_cast<std::uint8_t>(7 - (second & 7));
      cursor_colour_ = static_cast<std::uint8_t>(first & 0x0F);
      thin_cursor_ = (first & 0x10) != 0;
      cursor_dot_ = static_cast<std::uint8_t>((first >> 5) & 7);
      cursor_byte_ = static_cast<std::uint8_t>(((first >> 8) >> scale_) & 0x7F);
    }
  }
  std::uint16_t address = next();
  const std::uint16_t link = next();
  long_entry_ = (link & 2) != 0;
  if (long_entry_) {
    has_palette_ = (link & 4) != 0;
    entry_ = static_cast<std::uint16_t>(link & ~7);
  } else {
    entry_ = static_cast<std::uint16_t>(link & ~3);
  }
  if ((link & 1) != 0) {
    cursor_on_ = !cursor_on_;
  }
  if (out == nullptr) {
    return;
  }

  std::array<std::uint32_t, kColours> colours{};
  for (int index = 0; index < kColours; ++index) {
    const std::uint32_t value = rgb((dimmed_ << 4) | static_cast<int>((palette_ >> (4 * index)) & 0x0F));
    colours[static_cast<std::size_t>(index)] = colour ? value : grey(value);
  }
  const std::uint32_t cursor = colour ? rgb(cursor_colour_) : grey(rgb(cursor_colour_));
  const int bytes = (kWidth / 8) >> scale_;
  for (int position = 0; position < bytes; ++position) {
    const int bits0 = plane0[address];
    const int bits1 = planes12[2 * std::size_t{address}];
    const int bits2 = planes12[2 * std::size_t{address} + 1];
    address = static_cast<std::uint16_t>(address + 1);
    const bool cursor_here = cursor_on_ && position == cursor_byte_;
    for (int dot = 0; dot < 8; ++dot) {
      const int value = ((bits0 >> dot) & 1) | (((bits1 >> dot) & 1) << 1) | (((bits2 >> dot) & 1) << 2);
      const bool covered = cursor_here && (!thin_cursor_ || dot == cursor_dot_);
      const std::uint32_t shown = covered ? cursor : colours[static_cast<std::size_t>(value)];
      for (int copy = 0; copy < (1 << scale_); ++copy) {
        *out++ = shown;
      }
    }
  }
}

void Display::sync_state(emu::StateArchive& archive) {
  archive.section("display", 1, [&] {
    archive.sync("cursor_colour", cursor_colour_);
    archive.sync("thin_cursor", thin_cursor_);
    archive.sync("cursor_dot", cursor_dot_);
    archive.sync("cursor_byte", cursor_byte_);
  });
}

} // namespace vitrine::cores::uknc
