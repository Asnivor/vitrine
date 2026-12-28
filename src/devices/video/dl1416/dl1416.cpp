// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/video/dl1416.cpp (BSD-3-Clause, Dirk Best and Vas Crabb)
// Modifications: see dl1416.h

#include "devices/video/dl1416/dl1416.h"

#include <span>

namespace vitrine::devices {
namespace {

// The characters it has, from the space to the underscore; the other codes are blank.
constexpr std::uint8_t kFirst = 0x20;
constexpr std::array<std::uint16_t, 64> kSegments = {
    0x0000, 0x2421, 0x0480, 0x0F3C, 0x0FBB, 0x5F99, 0xA579, 0x4000, 0xC000, 0x3000, 0xFF00, 0x0F00, 0x1000,
    0x0300, 0x0020, 0x5000, 0x0CE1, 0x0C00, 0x0561, 0x0D21, 0x0D80, 0x09A1, 0x09E1, 0x0C01, 0x0DE1, 0x0DA1,
    0x0021, 0x1001, 0x5030, 0x0330, 0xA030, 0x0A07, 0x097F, 0x03CF, 0x0E3F, 0x00F3, 0x0C3F, 0x01F3, 0x01C3,
    0x02FB, 0x03CC, 0x0C33, 0x0C63, 0xC1C0, 0x00F0, 0x60CC, 0xA0CC, 0x00FF, 0x03C7, 0x80FF, 0x83C7, 0x03BB,
    0x0C03, 0x00FC, 0x50C0, 0x90CC, 0xF000, 0x6800, 0x5033, 0x00E1, 0xA000, 0x001E, 0x9000, 0x0030,
};
constexpr std::uint16_t kCursor = 0xFFFF;

} // namespace

void Dl1416::set_pins(std::uint8_t address, std::uint8_t data, bool select, bool write, bool cursor) {
  constexpr std::uint8_t kAddress = 0x03;
  constexpr std::uint8_t kData = 0x7F;
  if (write_ && !write) {
    address_ = address & kAddress;
    selected_ = !select;
  } else if (!write_ && write && selected_) {
    if (cursor) {
      codes_[address_] = data & kData;
    } else {
      // the cursor's write sets or clears it in all four places, a data line to each
      for (std::size_t place = 0; place < kCharacters; ++place) {
        cursors_[place] = ((data >> place) & 1) != 0;
      }
    }
  }
  write_ = write;
}

std::uint16_t Dl1416::segments_of(std::uint8_t code) {
  return code < kFirst || code >= kFirst + kSegments.size() ? std::uint16_t{0} : kSegments[code - kFirst];
}

std::uint16_t Dl1416::segments(std::size_t character) const {
  const std::size_t place = kCharacters - 1 - character;
  const std::uint16_t shown = segments_of(codes_[place]);
  return cursors_[place] && codes_[place] >= kFirst && codes_[place] < kFirst + kSegments.size() ? kCursor : shown;
}

void Dl1416::sync_state(emu::StateArchive& archive, const char* name) {
  archive.section(name, 1, [&] {
    archive.sync_array("codes", std::span(codes_));
    archive.sync_array("cursors", std::span(cursors_));
    archive.sync("address", address_);
    archive.sync("selected", selected_);
    archive.sync("write", write_);
  });
}

} // namespace vitrine::devices
