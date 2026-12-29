// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/video/dl1416.cpp (BSD-3-Clause, Dirk Best and Vas Crabb)
// Modifications: rewritten as a plain class with no callbacks; the segment table is MAME's

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

// Litronix's DL1416T: four characters of sixteen segments each, with their own memory, decoder and driver, so that a
// computer writes them once and leaves them alone.
//
// Segments, a bit each:
//
//    000 111
//   7D  A  E2
//   7 D A E 2
//    888 999
//   6  CBF  3
//   6 C B F 3
//    555 444
class Dl1416 {
public:
  static constexpr std::size_t kCharacters = 4;

  // The pins, all at once: the address (0 is the rightmost character), the data (7 bits), and the select, write and
  // cursor lines as levels, each active when it is low. The address and select are taken as the write line falls, and
  // the data is written as it rises.
  void set_pins(std::uint8_t address, std::uint8_t data, bool select, bool write, bool cursor);

  // What a character shows, counted from the left.
  [[nodiscard]] std::uint16_t segments(std::size_t character) const;
  // What a code looks like: the DL1414, which has no cursor, no select line and no latch for the address, has the same.
  [[nodiscard]] static std::uint16_t segments_of(std::uint8_t code);
  // And its code.
  [[nodiscard]] std::uint8_t code(std::size_t character) const { return codes_[kCharacters - 1 - character]; }

  void sync_state(emu::StateArchive& archive, const char* name);

private:
  std::array<std::uint8_t, kCharacters> codes_{};
  std::array<bool, kCharacters> cursors_{};
  std::uint8_t address_ = 0;
  bool selected_ = false;
  bool write_ = true;
};

} // namespace vitrine::devices
