// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME src/devices/video/hd61830.cpp and hd61830.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/video/hd61830/hd61830.h"

#include <span>

namespace vitrine::devices {
namespace {

constexpr std::uint8_t kGraphic = 0x02;
constexpr std::uint8_t kDisplayOn = 0x20;

enum Instruction : std::uint8_t {
  kModeControl = 0x0,
  kCharacterPitch = 0x1,
  kCharacters = 0x2,
  kStartLow = 0x8,
  kStartHigh = 0x9,
  kCursorLow = 0xA,
  kCursorHigh = 0xB,
  kWriteData = 0xC,
  kClearBit = 0xE,
  kSetBit = 0xF,
};

std::uint16_t with_low(std::uint16_t word, std::uint8_t value) {
  return static_cast<std::uint16_t>((word & 0xFF00) | value);
}
std::uint16_t with_high(std::uint16_t word, std::uint8_t value) {
  return static_cast<std::uint16_t>((word & 0x00FF) | (value << 8));
}

} // namespace

void Hd61830::reset() {
  memory_.fill(0);
  instruction_ = 0;
  mode_ = 0;
  output_ = 0;
  dots_ = 6;
  bytes_ = 2;
  start_ = 0;
  cursor_ = 0;
}

std::uint8_t Hd61830::read_data() {
  const std::uint8_t value = output_;
  output_ = at_cursor();
  ++cursor_;
  return value;
}

void Hd61830::write_data(std::uint8_t value) {
  switch (instruction_) {
  case kModeControl: mode_ = value; break;
  case kCharacterPitch: dots_ = (value & 7) + 1; break;
  case kCharacters: bytes_ = ((value & 0x7F) + 2) & ~1; break; // an odd number is one more
  case kStartLow: start_ = with_low(start_, value); break;
  case kStartHigh: start_ = with_high(start_, value); break;
  case kCursorLow: {
    // Bit 7 falling carries into the high byte, as it does when the address counts.
    const bool carry = (cursor_ & 0x80) != 0 && (value & 0x80) == 0;
    cursor_ = with_low(static_cast<std::uint16_t>(cursor_ + (carry ? 0x100 : 0)), value);
    break;
  }
  case kCursorHigh: cursor_ = with_high(cursor_, value); break;
  case kWriteData:
    at_cursor() = value;
    ++cursor_;
    break;
  case kClearBit:
    at_cursor() &= static_cast<std::uint8_t>(~(1u << (value & 7)));
    ++cursor_;
    break;
  case kSetBit:
    at_cursor() |= static_cast<std::uint8_t>(1u << (value & 7));
    ++cursor_;
    break;
  default: break; // the rows scanned, and the character mode's cursor
  }
}

bool Hd61830::lit(int column, int row) const {
  constexpr std::uint8_t kShown = kDisplayOn | kGraphic;
  if ((mode_ & kShown) != kShown || column >= bytes_ * dots_) {
    return false;
  }
  // The lower half follows the upper in memory, so rows simply count on.
  const std::size_t at = static_cast<std::size_t>(start_ + row * bytes_ + column / dots_) % kMemory;
  return ((memory_[at] >> (column % dots_)) & 1) != 0;
}

void Hd61830::sync_state(emu::StateArchive& archive) {
  archive.section("hd61830", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync("instruction", instruction_);
    archive.sync("mode", mode_);
    archive.sync("output", output_);
    archive.sync("dots", dots_);
    archive.sync("bytes", bytes_);
    archive.sync("start", start_);
    archive.sync("cursor", cursor_);
  });
}

} // namespace vitrine::devices
