// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/bml3/s1_picture.h"

#include <span>

namespace vitrine::cores::bml3 {
namespace {

constexpr std::uint8_t kThroughKeptBytes = 0x08;
constexpr std::uint8_t kMasked = 0x80;
constexpr int kShownShift = 5;
constexpr std::uint8_t kSecondPage = 0x02;
constexpr int kPageSize = 0x2000;

// Bits 2, 1 and 0 are green, red and blue, and bit 3 makes them brighter. How bright either is on Hitachi's monitor is
// an estimate.
constexpr std::uint32_t colour_of(std::uint8_t value) {
  const bool bright = (value & 8) != 0;
  const std::uint32_t on = bright ? 0xFF : 0xAA;
  const std::uint32_t off = value == 8 ? 0x55 : 0x00;
  const std::uint32_t red = (value & 2) != 0 ? on : off;
  const std::uint32_t green = (value & 4) != 0 ? on : off;
  const std::uint32_t blue = (value & 1) != 0 ? on : off;
  return 0xFF000000 | red << 16 | green << 8 | blue;
}

} // namespace

void S1Picture::power_on() {
  text.fill(0);
  text_colours.fill(0);
  for (auto& plane : planes) {
    plane.fill(0);
  }
  reset();
}

void S1Picture::reset() { registers_.fill(0); }

std::uint8_t S1Picture::peek_planes(std::size_t address) const {
  std::uint8_t value = 0;
  for (std::size_t plane = 0; plane < kPlanes; ++plane) {
    if (((registers_[kSelected] >> plane) & 1) != 0) {
      value |= planes[plane][address % kPlaneSize];
    }
  }
  return value;
}

std::uint8_t S1Picture::read_planes(std::size_t address) {
  if ((registers_[kSelected] & kThroughKeptBytes) != 0) {
    for (std::size_t plane = 0; plane < kPlanes; ++plane) {
      registers_[kKept + plane] = planes[plane][address % kPlaneSize];
    }
  }
  return peek_planes(address);
}

void S1Picture::write_planes(std::size_t address, std::uint8_t value) {
  const std::uint8_t writing = registers_[kWriting];
  for (std::size_t plane = 0; plane < kPlanes; ++plane) {
    if (((registers_[kSelected] >> plane) & 1) == 0) {
      continue;
    }
    std::uint8_t written = value;
    if ((registers_[kSelected] & kThroughKeptBytes) != 0) {
      written = registers_[kKept + plane];
      if ((writing & kMasked) != 0) {
        const bool lit = ((writing >> plane) & 1) != 0;
        written = static_cast<std::uint8_t>(lit ? written | value : written & ~value);
      }
    }
    planes[plane][address % kPlaneSize] = written;
  }
}

std::uint8_t S1Picture::read_register(int number) const {
  return registers_[static_cast<std::size_t>(number) % kRegisters];
}

void S1Picture::write_register(int number, std::uint8_t value) {
  registers_[static_cast<std::size_t>(number) % kRegisters] = value;
}

// A row's eight lines are 2K apart in the fine picture. The other has 40 bytes in a line, 1K between the lines and two
// pages.
S1Picture::Dots S1Picture::dots(int address, int line) const {
  const bool fine = (registers_[kMode] & kFineDots) != 0;
  int place = (line << 11) | (address & 0x7FF);
  if (!fine) {
    const int page = (registers_[kShown] & kSecondPage) != 0 ? kPageSize : 0;
    place = page | (line << 10) | ((address >> 1) & 0x3FF);
  }
  const int shown = registers_[kShown] >> kShownShift;
  Dots row{};
  for (int dot = 0; dot < kDots; ++dot) {
    const int bit = fine ? 7 - dot : 7 - ((address & 1) * kDots + dot) / 2;
    std::size_t colour = 0;
    for (std::size_t plane = 0; plane < kPlanes; ++plane) {
      colour |= static_cast<std::size_t>((planes[plane][static_cast<std::size_t>(place)] >> bit) & 1) << plane;
    }
    row[static_cast<std::size_t>(dot)] =
        colour_of(registers_[kPalette + (colour & static_cast<std::size_t>(shown))] & 0x0F);
  }
  return row;
}

void S1Picture::sync_state(emu::StateArchive& archive) {
  archive.section("s1_picture", 1, [&] {
    archive.sync_array("text", std::span(text));
    archive.sync_array("text_colours", std::span(text_colours));
    archive.sync_array("blue", std::span(planes[0]));
    archive.sync_array("red", std::span(planes[1]));
    archive.sync_array("green", std::span(planes[2]));
    archive.sync_array("registers", std::span(registers_));
  });
}

} // namespace vitrine::cores::bml3
