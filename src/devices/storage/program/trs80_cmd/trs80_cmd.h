// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Robbbert
// Derived from: MAME @ db241df3f0 src/mame/trs/trs80_quik.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::devices {

// A TRS-80 /CMD file's loader records: 01 loads a block (its length includes the address, and 0, 1 and 2 stand for 256, 257
// and 258), 02 sets the transfer address (a few real files give it a length of 0), and every other code is a comment the
// loader skips (the Model 4 technical reference, "File Loader"); 05 is the program's name.
struct Trs80Cmd {
  struct Block {
    std::uint16_t address = 0;
    std::span<const std::uint8_t> data; // in the file it was read from
  };
  std::span<const std::uint8_t> name;
  std::vector<Block> blocks;
  std::optional<std::uint16_t> start;
  bool odd_records = false; // some have a code above 1F, which no real file does
};
// Nothing if the records don't add up, or load nothing.
[[nodiscard]] std::optional<Trs80Cmd> read_trs80_cmd(std::span<const std::uint8_t> file);

} // namespace vitrine::devices
