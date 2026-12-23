// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::devices {

// A program or data file of the Elektronika BK, as a .bin file and the tape's header have it: where it goes in memory
// and its bytes.
struct BkFile {
  std::uint16_t address = 0;
  std::vector<std::uint8_t> data;
};

// Reads a .bin: two words, the address and the length, and then the data. A file that is longer than it says (disks
// are read in whole blocks) loses its end; one that is shorter throws TapeFormatError.
[[nodiscard]] BkFile read_bk_bin(std::span<const std::uint8_t> image);

// The file as the BK-0010's monitor writes it to a cassette. The name takes 16 characters in the machine's own code
// (KOI-7 Latin letters here).
[[nodiscard]] std::vector<TapeBlock> bk_tape_blocks(const BkFile& file, std::string_view name);

// A name for the tape from a file's: without its folders and extension, in capitals, 16 characters at most.
[[nodiscard]] std::string bk_tape_name(std::string_view file_name);

} // namespace vitrine::devices
