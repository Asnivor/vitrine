// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Written from the Pasopia 7's circuit diagrams as a magazine printed them; the BIOS's use of the ports and MAME's
// driver (src/mame/toshiba/pasopia7.cpp, BSD-3-Clause, Angelo Salese) agree with them.

#include "cores/pasopia/video7.h"

#include <algorithm>

namespace vitrine::cores::pasopia {
namespace {

// Port &08: the text's colour in bits 0 to 2 when the attributes are the monochrome ones.
constexpr std::uint8_t kColourMask = 0x07;
constexpr std::uint8_t kMonochrome = 0x08;
constexpr std::uint8_t kNarrow = 0x20;
constexpr std::uint8_t kGraphics = 0x80;

// Port &0C: bits 0 to 2 let the CPU's data through to the blue, red and green planes, bits 4 to 6 select them.
constexpr int kSelectShift = 4;
constexpr int kGreen = 2;

// Port &0D
constexpr std::uint8_t kAttributeMask = 0x0F;
constexpr int kPageShift = 4;
constexpr int kPageMask = 7;

// Port &0E
constexpr std::uint8_t kWritePalette = 0x04;
constexpr std::uint8_t kTextOnly = 0x08;
constexpr std::uint8_t kKeepAttribute = 0x10;
constexpr std::uint8_t kBlinkOff = 0x20;

// Port &09
constexpr std::uint8_t kDisplaying = 0x08;
constexpr std::uint8_t kCrt = 0x10; // not the liquid crystal display
constexpr std::uint8_t kVsync = 0x20;

// A cell's attribute in colour
constexpr std::uint8_t kReverseOrGraphics = 0x08;
constexpr std::uint8_t kGreenPlane = 0x08; // with a colour besides, a bitmap in that colour in the text's place
// and in monochrome
constexpr std::uint8_t kHidden = 0x01;
constexpr std::uint8_t kReverse = 0x02;
constexpr std::uint8_t kBlink = 0x04;

constexpr int kReversedFont = 0x800;
constexpr std::uint8_t kGraphicsInFront = 0x08; // in the palette
constexpr int kPaletteMask = 0x0F;
constexpr int kCellMask = 0x7FF;
constexpr int kRasterMask = 7;
constexpr int kPlane = static_cast<int>(Video7::kPlaneSize);

} // namespace

void Video7::set_font(std::span<const std::uint8_t> font) {
  std::ranges::copy(font.first(std::min(font.size(), font_.size())), font_.begin());
}

void Video7::power_on() {
  vram_.fill(0);
  attributes_.fill(0);
  palette_.fill(0);
  read_attribute_ = 0;
}

void Video7::reset() {
  // The 8255s' ports become inputs and float high.
  write_mode(0xFF);
  planes_ = 0xFF;
  attribute_ = 0xFF;
  control_ = 0xFF;
}

void Video7::write_mode(std::uint8_t value) {
  mode_ = value;
  display_.set_wide_characters(!mode(kNarrow));
}

std::uint8_t Video7::peek(int address) const {
  std::uint8_t value = 0xFF;
  for (int plane = 0; plane <= kGreen; ++plane) {
    const bool selected = (planes_ & (1 << (plane + kSelectShift))) != 0;
    const bool connected = (planes_ & (1 << plane)) != 0;
    if (selected && connected) {
      value &= vram_[static_cast<std::size_t>(plane * kPlane + address)];
    }
  }
  return value;
}

std::uint8_t Video7::read(int address) {
  if ((planes_ & (1 << (kGreen + kSelectShift))) != 0) {
    read_attribute_ = attributes_[static_cast<std::size_t>(address)];
  }
  return peek(address);
}

void Video7::write(int address, std::uint8_t value) {
  if ((control_ & kWritePalette) != 0) {
    palette_[static_cast<std::size_t>(address & kPaletteMask)] = static_cast<std::uint8_t>(value & 0x0F);
  }
  for (int plane = 0; plane <= kGreen; ++plane) {
    if ((planes_ & (1 << (plane + kSelectShift))) == 0) {
      continue;
    }
    const bool connected = (planes_ & (1 << plane)) != 0;
    vram_[static_cast<std::size_t>(plane * kPlane + address)] = connected ? value : std::uint8_t{0xFF};
    if (plane == kGreen) {
      const std::uint8_t attribute = (control_ & kKeepAttribute) != 0 ? read_attribute_ : attribute_;
      attributes_[static_cast<std::size_t>(address)] = static_cast<std::uint8_t>(attribute & kAttributeMask);
    }
  }
}

std::uint8_t Video7::status() const {
  int value = kCrt | (read_attribute_ & 0x07);
  value |= (read_attribute_ & 0x02) != 0 ? 0x40 : 0;
  value |= (read_attribute_ & 0x08) != 0 ? 0x80 : 0;
  value |= display_.displaying() ? kDisplaying : 0;
  value |= display_.vsync() ? kVsync : 0;
  return static_cast<std::uint8_t>(value);
}

void Video7::paint(const Display::Character& character, std::span<std::uint32_t> periods) const {
  const int cell = (character.address & kCellMask) << 3;
  const int raster = character.raster & kRasterMask;
  const bool graphics = mode(kGraphics);
  // The red and blue planes always follow the raster. The text, with its attributes, does so only in the graphics
  // mode: else it has eight pages.
  const int page = (attribute_ >> kPageShift) & kPageMask;
  const auto text_address = static_cast<std::size_t>(cell | (graphics ? raster : page));
  const auto address = static_cast<std::size_t>(cell | raster);

  const std::uint8_t code = vram_[2 * kPlaneSize + text_address];
  const std::uint8_t attribute = attributes_[text_address];
  const int blue = vram_[address];
  const int red = vram_[kPlaneSize + address];
  int green = 0;
  int dots = 0;
  bool reverse = false;
  int colour = attribute & kColourMask;
  if (mode(kMonochrome)) {
    colour = mode_ & kColourMask;
    reverse = (attribute & kReverse) != 0;
  } else if (!graphics) {
    reverse = (attribute & kReverseOrGraphics) != 0;
  }
  if (graphics && attribute == kGreenPlane) {
    green = code;
  } else if (graphics && (attribute & kReverseOrGraphics) != 0) {
    dots = code;
  } else {
    const int half = reverse != character.cursor ? kReversedFont : 0;
    dots = font_[static_cast<std::size_t>(half | (code << 3) | raster)];
  }
  if (mode(kMonochrome)) {
    const bool blinked_off = (attribute & kBlink) != 0 && (control_ & kBlinkOff) != 0;
    if ((attribute & kHidden) != 0 || blinked_off) {
      dots = 0;
    }
  }

  // The palette's upper half serves every other period: the second half of a wide dot, or every other narrow one.
  const int periods_per_dot = static_cast<int>(periods.size()) / 8;
  for (std::size_t period = 0; period < periods.size(); ++period) {
    const int bit = 7 - static_cast<int>(period) / periods_per_dot;
    int pen = 0;
    if ((control_ & kTextOnly) == 0) {
      const int index = ((blue >> bit) & 1) | (((red >> bit) & 1) << 1) | (((green >> bit) & 1) << 2) |
                        ((period & 1) != 0 ? 8 : 0);
      pen = palette_[static_cast<std::size_t>(index)];
    }
    const bool text = ((dots >> bit) & 1) != 0 && (pen & kGraphicsInFront) == 0;
    periods[period] = kColours[static_cast<std::size_t>(text ? colour : pen & kColourMask)];
  }
}

void Video7::sync_state(emu::StateArchive& archive) {
  archive.section("video7", 1, [&] {
    archive.sync_array("vram", std::span(vram_));
    archive.sync_array("attributes", std::span(attributes_));
    archive.sync_array("palette", std::span(palette_));
    archive.sync("mode", mode_);
    archive.sync("planes", planes_);
    archive.sync("attribute", attribute_);
    archive.sync("control", control_);
    archive.sync("read_attribute", read_attribute_);
  });
}

} // namespace vitrine::cores::pasopia
