// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// No circuit diagram of the first Pasopia was found. The picture's logic is documented by MAME's driver
// (src/mame/toshiba/pasopia.cpp, BSD-3-Clause, Angelo Salese and AJR); the use of the status bits by T-BASIC's ROM.

#include "cores/pasopia/video.h"

#include <algorithm>

namespace vitrine::cores::pasopia {
namespace {

// Port &08
constexpr std::uint8_t kBackgroundMask = 0x07;
constexpr std::uint8_t kNarrow = 0x20;
constexpr std::uint8_t kColourGraphics = 0x40; // two dots of any colour in a cell
constexpr std::uint8_t kFineGraphics = 0x80;   // eight dots
// Port &0A
constexpr std::uint8_t kWriteInhibit = 0x40;
constexpr std::uint8_t kNinthBitOut = 0x80;
// Port &09
constexpr std::uint8_t kCrt = 0x10; // not the liquid crystal display
constexpr std::uint8_t kVsync = 0x20;
constexpr std::uint8_t kBlanking = 0x40;
constexpr std::uint8_t kNinthBitIn = 0x80;

constexpr std::uint16_t kNinthBit = 0x100;
constexpr int kColourCodeMask = 0x1F8;
constexpr int kColourCode = 0x0F8; // &F8 to &FF
constexpr int kCellMask = 0x7FF;
constexpr int kCellBits = 11;
constexpr std::uint32_t kCursorColour = kColours[7];

} // namespace

void Video::set_font(std::span<const std::uint8_t> font) {
  std::ranges::copy(font.first(std::min(font.size(), font_.size())), font_.begin());
}

void Video::power_on() {
  vram_.fill(0);
  text_colour_ = 7;
}

void Video::reset() {
  // The 8255s' ports become inputs and float high, which inhibits writing.
  control_ = 0xFF;
  address_ = 0xFF;
  data_ = 0xFF;
  write_mode(0xFF);
}

void Video::store() {
  if ((control_ & kWriteInhibit) == 0) {
    const int ninth = (control_ & kNinthBitOut) != 0 ? kNinthBit : 0;
    vram_[static_cast<std::size_t>(((control_ & 0x3F) << 8) | address_)] = static_cast<std::uint16_t>(ninth | data_);
  }
}

void Video::write_address(std::uint8_t value) {
  address_ = value;
  store();
}

void Video::write_data(std::uint8_t value) {
  data_ = value;
  store();
}

void Video::write_control(std::uint8_t value) {
  control_ = value;
  store();
}

void Video::write_mode(std::uint8_t value) {
  mode_ = value;
  display_.set_wide_characters((mode_ & kNarrow) == 0);
}

std::uint8_t Video::status() const {
  int value = kCrt;
  value |= display_.vsync() ? kVsync : 0;
  value |= display_.displaying() ? 0 : kBlanking;
  value |= (word() & kNinthBit) != 0 ? kNinthBitIn : 0;
  return static_cast<std::uint8_t>(value);
}

void Video::paint(const Display::Character& character, std::span<std::uint32_t> periods) {
  const bool fine = (mode_ & kFineGraphics) != 0;
  const bool coloured = (mode_ & kColourGraphics) != 0;
  int line = 0;
  if (fine) {
    line = character.raster & 7;
  } else if (coloured) {
    line = character.raster & 6;
  }
  const int cell = vram_[static_cast<std::size_t>((line << kCellBits) | (character.address & kCellMask))];
  const bool ninth = (cell & kNinthBit) != 0;
  const bool colour_code = (cell & kColourCodeMask) == kColourCode;
  if (colour_code) {
    text_colour_ = static_cast<std::uint8_t>(cell & 7);
  }
  const std::uint32_t background = kColours[mode_ & kBackgroundMask];
  if (character.cursor) {
    std::ranges::fill(periods, kCursorColour);
    return;
  }
  if (coloured && ninth) {
    const std::size_t half = periods.size() / 2;
    std::ranges::fill(periods.first(half), kColours[static_cast<std::size_t>((cell >> 4) & 7)]);
    std::ranges::fill(periods.last(half), kColours[static_cast<std::size_t>(cell & 7)]);
    return;
  }
  int dots = 0;
  if (!colour_code && (character.raster & 8) == 0) {
    dots = fine && ninth ? cell & 0xFF
                         : font_[static_cast<std::size_t>(((cell & 0xFF) << 3) | (character.raster & 7))];
    if (ninth && !fine && !coloured) {
      dots ^= 0xFF;
    }
  }
  const std::uint32_t ink = kColours[text_colour_];
  const int periods_per_dot = static_cast<int>(periods.size()) / 8;
  for (std::size_t period = 0; period < periods.size(); ++period) {
    const int bit = 7 - static_cast<int>(period) / periods_per_dot;
    periods[period] = ((dots >> bit) & 1) != 0 ? ink : background;
  }
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("video", 1, [&] {
    archive.sync_array("vram", std::span(vram_));
    archive.sync("address", address_);
    archive.sync("data", data_);
    archive.sync("control", control_);
    archive.sync("mode", mode_);
    archive.sync("text_colour", text_colour_);
  });
}

} // namespace vitrine::cores::pasopia
