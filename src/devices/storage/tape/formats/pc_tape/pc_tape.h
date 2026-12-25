// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::devices {

// What the header of a file on an IBM PC's cassette says (README.md).
struct PcTapeFile {
  std::string name; // without the spaces after it
  std::uint8_t kind = 0;

  [[nodiscard]] bool is_basic() const; // LOAD reads it; BLOAD the others
};

// The first file whose header can be read in a tape's signal.
[[nodiscard]] std::optional<PcTapeFile> decode_pc_tape(const std::vector<TapeBlock>& blocks);

} // namespace vitrine::devices
