// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/devices/video/hd61830.cpp and hd61830.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Hitachi's HD61830, an LCD controller with up to 64K of display memory, here 8K. In its graphic mode a byte is a row of
// up to eight dots, the leftmost in bit 0; in its character mode it is a character, whose dots are the machine's to give,
// as nobody has dumped the ROM on the chip that has them. The panel is scanned as two halves at once, one below the other.
//
// Not modelled: the busy flag, and the dots an outside character generator gives.
class Hd61830 {
public:
  static constexpr std::size_t kFontCharacters = 96; // from the space
  static constexpr std::size_t kFontRows = 7;

  void reset();

  // The characters' dots, seven rows of five to each, the leftmost in bit 0.
  void set_font(std::span<const std::uint8_t> font);

  [[nodiscard]] static std::uint8_t read_status() { return 0; } // never busy
  [[nodiscard]] std::uint8_t read_data();
  void write_instruction(std::uint8_t value) { instruction_ = value; }
  void write_data(std::uint8_t value);

  // Once a picture: the cursor and the character under it blink by it.
  void count_picture() { ++pictures_; }

  [[nodiscard]] bool lit(int column, int row) const;

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kMemory = 0x2000;

  [[nodiscard]] bool lit_character(int column, int row) const;
  [[nodiscard]] std::uint8_t& at_cursor() { return memory_[cursor_ % kMemory]; }

  std::array<std::uint8_t, kMemory> memory_{};
  std::uint8_t instruction_ = 0;
  std::uint8_t mode_ = 0;
  std::uint8_t output_ = 0; // a read gives the byte fetched by the one before
  int dots_ = 6;            // in a byte
  int bytes_ = 2;           // in a row
  std::uint16_t start_ = 0;
  std::uint16_t cursor_ = 0;
  int rows_ = 1;        // of dots in a character
  int cursor_row_ = 0;  // the cursor's
  std::uint8_t pictures_ = 0;
  std::array<std::uint8_t, kFontCharacters * kFontRows> font_{};
};

} // namespace vitrine::devices
