// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME src/devices/video/hd61830.cpp and hd61830.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// Hitachi's HD61830, an LCD controller with up to 64K of display memory, here 8K. In its graphic mode a byte is a row of
// up to eight dots, the leftmost in bit 0. The panel is scanned as two halves at once, one below the other.
//
// Not modelled: the character mode, whose generator is a ROM on the chip, and the busy flag.
class Hd61830 {
public:
  void reset();

  [[nodiscard]] static std::uint8_t read_status() { return 0; } // never busy
  [[nodiscard]] std::uint8_t read_data();
  void write_instruction(std::uint8_t value) { instruction_ = value; }
  void write_data(std::uint8_t value);

  [[nodiscard]] bool lit(int column, int row) const;

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kMemory = 0x2000;

  [[nodiscard]] std::uint8_t& at_cursor() { return memory_[cursor_ % kMemory]; }

  std::array<std::uint8_t, kMemory> memory_{};
  std::uint8_t instruction_ = 0;
  std::uint8_t mode_ = 0;
  std::uint8_t output_ = 0; // a read gives the byte fetched by the one before
  int dots_ = 6;            // in a byte
  int bytes_ = 2;           // in a row
  std::uint16_t start_ = 0;
  std::uint16_t cursor_ = 0;
};

} // namespace vitrine::devices
