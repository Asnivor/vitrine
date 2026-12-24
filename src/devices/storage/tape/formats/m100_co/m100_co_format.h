// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::devices {

// A machine-code file of the TRS-80 Model 100 and its relatives (.co): three words, the address it loads at, its length
// and the address it starts at (0: none), then the bytes.
struct M100Program {
  std::uint16_t load = 0;
  std::uint16_t start = 0;
  std::span<const std::uint8_t> bytes;
};
[[nodiscard]] std::optional<M100Program> read_m100_program(std::span<const std::uint8_t> file);

// The program as CSAVEM would have recorded it, for CLOADM and RUNM "CAS:". Throws TapeFormatError for anything else.
[[nodiscard]] std::vector<TapeBlock> read_m100_co(std::span<const std::uint8_t> file, std::string_view name);

} // namespace vitrine::devices
