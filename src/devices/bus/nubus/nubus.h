// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont
// Derived from: MAME @ db241df3f0 src/devices/bus/nubus/nubus.cpp (the declaration ROM's byte lanes), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// What the Macintosh's NuBus cards have in common (README.md). A card answers in its slot's 16 MB, $Fs000000 to
// $FsFFFFFF; it is given addresses inside that.
inline constexpr std::uint32_t kNubusSlotSize = 0x1000000;

// Where a card's picture has got to: the line, counted from the first one shown, and the pixel of it.
struct NubusBeam {
  int line = 0;
  int x = 0;
};

// The raster a card makes for its monitor.
struct NubusRaster {
  std::uint32_t pixel_clock = 0; // hertz
  int width = 0;
  int height = 0;
  int line_pixels = 0; // with the blanking
  int lines = 0;
};

// A card's declaration ROM as the bus shows it, ending at the top of the slot. Its last byte says which of the four byte
// lanes the chip is wired to; the others read as `idle`. `reversed` is for a chip whose address lines run backwards.
// Empty if the ROM isn't one.
std::vector<std::uint8_t> nubus_declaration_rom(std::span<const std::uint8_t> chip, bool reversed, std::uint8_t idle = 0);

// The byte, word or longword at `address` of memory in the bus's order (the first byte highest).
[[nodiscard]] std::uint32_t nubus_load(std::span<const std::uint8_t> memory, std::uint32_t address, int bytes);
void nubus_store(std::span<std::uint8_t> memory, std::uint32_t address, std::uint32_t value, int bytes);

// What a processor with a 32-bit bus puts on it for a write: a byte or word is repeated on the lanes it isn't for.
[[nodiscard]] constexpr std::uint32_t nubus_smear(std::uint32_t value, int bytes) {
  return bytes == 1 ? (value & 0xff) * 0x01010101u : bytes == 2 ? (value & 0xffff) * 0x00010001u : value;
}
// The part of a longword that a read of `bytes` at `address` gets.
[[nodiscard]] constexpr std::uint32_t nubus_lanes(std::uint32_t value, std::uint32_t address, int bytes) {
  const int shift = 32 - 8 * (static_cast<int>(address & 3) + bytes);
  const std::uint32_t mask = bytes == 1 ? 0xffu : bytes == 2 ? 0xffffu : 0xffffffffu;
  return shift < 0 ? value & mask : (value >> shift) & mask;
}

} // namespace vitrine::devices
