// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::neo6502 {

inline constexpr int kControlPort = 0xFF00; // command, function, error, flags, then the parameters
inline constexpr int kWidth = 320;
inline constexpr int kHeight = 240;

// The three memories that the API's calls reach. Addresses wrap at the end of each: on the board, what lies past them
// is other data of the firmware's.
struct Memory {
  std::array<std::uint8_t, 0x10000> ram{};              // the 65C02's
  std::array<std::uint8_t, 0x8000> objects{};           // pictures of tiles and sprites
  std::array<std::uint8_t, kWidth * kHeight> picture{}; // low nibble: the background; high nibble: the sprites

  [[nodiscard]] std::uint8_t read(int address) const { return ram[static_cast<std::size_t>(address & 0xFFFF)]; }
  void write(int address, std::uint8_t value) { ram[static_cast<std::size_t>(address & 0xFFFF)] = value; }
  [[nodiscard]] int word(int address) const { return read(address) | read(address + 1) << 8; }
  [[nodiscard]] int signed_word(int address) const { return static_cast<std::int16_t>(word(address)); }
  void write_word(int address, int value) {
    write(address, static_cast<std::uint8_t>(value));
    write(address + 1, static_cast<std::uint8_t>(value >> 8));
  }
  [[nodiscard]] std::uint32_t long_word(int address) const {
    return static_cast<std::uint32_t>(word(address)) | static_cast<std::uint32_t>(word(address + 2)) << 16;
  }
  void write_long(int address, std::uint32_t value) {
    write_word(address, static_cast<int>(value & 0xFFFF));
    write_word(address + 2, static_cast<int>(value >> 16));
  }
  [[nodiscard]] std::uint8_t object(int address) const { return objects[static_cast<std::size_t>(address & 0x7FFF)]; }
};

} // namespace vitrine::neo6502
