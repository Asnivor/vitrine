// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/ins8154/ins8154.h"

namespace vitrine::devices {
namespace {

// Below 20h each address is one line: bits 0-2 its number, bit 3 its port and, for a write, bit 4 what it becomes.
constexpr std::uint8_t kPortA = 0x20;
constexpr std::uint8_t kPortB = 0x21;
constexpr std::uint8_t kDirectionA = 0x22;
constexpr std::uint8_t kDirectionB = 0x23;

} // namespace

void Ins8154::reset() { lines_ = {}; }

std::uint8_t Ins8154::read(std::uint8_t address, std::uint8_t a, std::uint8_t b) const {
  const std::array<std::uint8_t, 2> levels = {lines_[0].level(a), lines_[1].level(b)};
  if (address < kPortA) { // the line on bit 7
    const std::uint8_t level = levels[(address >> 3) & 1];
    return ((level >> (address & 7)) & 1) != 0 ? 0x80 : 0x00;
  }
  switch (address) {
  case kPortA:
    return levels[0];
  case kPortB:
    return levels[1];
  default:
    return 0xFF;
  }
}

void Ins8154::write(std::uint8_t address, std::uint8_t value) {
  if (address < kPortA) {
    std::uint8_t& latch = lines_[(address >> 3) & 1].latch;
    const int line = 1 << (address & 7);
    latch = static_cast<std::uint8_t>((address & 0x10) != 0 ? latch | line : latch & ~line);
    return;
  }
  switch (address) {
  case kPortA:
    lines_[0].latch = value;
    break;
  case kPortB:
    lines_[1].latch = value;
    break;
  case kDirectionA:
    lines_[0].direction = value;
    break;
  case kDirectionB:
    lines_[1].direction = value;
    break;
  default:
    break; // the mode register: only the basic mode is modelled
  }
}

void Ins8154::sync_state(emu::StateArchive& archive) {
  archive.section("ins8154", 1, [&] {
    for (Lines& lines : lines_) {
      archive.sync("latch", lines.latch);
      archive.sync("direction", lines.direction);
    }
  });
}

} // namespace vitrine::devices
