// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

// A National JR-100's program as the .prg files of its emulators keep it: a name, an address and the bytes.
struct Jr100Program {
  std::string name;
  std::uint16_t address = 0;
  bool machine_code = false; // else BASIC
  std::vector<std::uint8_t> data;
};

[[nodiscard]] bool is_jr100_prg(std::span<const std::uint8_t> image);

// Throws TapeFormatError.
[[nodiscard]] Jr100Program read_jr100_prg(std::span<const std::uint8_t> image);

// The tape that the machine's SAVE or MSAVE of the program records: a block for the header and one for the bytes.
[[nodiscard]] std::vector<TapeBlock> jr100_tape_blocks(const Jr100Program& program);

} // namespace vitrine::devices
