// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::devices {

// What a program file for a CDP1802 machine holds: bytes for one place in memory, or for several.
struct CosmacBlock {
  std::uint16_t address = 0;
  std::vector<std::uint8_t> data;
};

enum class CosmacProgramKind : std::uint8_t {
  MachineCode, // the CDP1802's own, from address 0 unless the file says otherwise
  Chip8,       // for the CHIP-8 interpreter, from 0200
  Chip8X,      // for CHIP-8X, the one with colour, from 0300
};

struct CosmacProgram {
  CosmacProgramKind kind = CosmacProgramKind::MachineCode;
  std::vector<CosmacBlock> blocks;

  // One past the highest address used.
  [[nodiscard]] std::size_t end() const;
};

// Reads a program by its name's extension and its contents:
//   .hex, or anything that starts with a colon   Intel HEX, or lines of ":0000 F8 50 ..." as listings print it
//   .ch8 .c8                                     CHIP-8
//   .c8x                                         CHIP-8X
//   .bin                                         machine code if it begins like it, else CHIP-8
//   anything else                                machine code
// Throws std::runtime_error for an empty file, a broken HEX record or a program too long for its place.
[[nodiscard]] CosmacProgram read_cosmac_program(std::span<const std::uint8_t> image, std::string_view name);

// True for Intel HEX or a listing.
[[nodiscard]] bool is_cosmac_hex(std::span<const std::uint8_t> image);
[[nodiscard]] std::vector<CosmacBlock> read_cosmac_hex(std::span<const std::uint8_t> image);

} // namespace vitrine::devices
