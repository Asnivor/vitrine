// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

// A piece of memory that a HomeLab saved.
struct HomelabFile {
  std::string name; // in UTF-8, with the HomeLab 3's accented letters
  std::uint16_t address = 0;
  std::vector<std::uint8_t> data;
  bool whole = false; // every byte is there, and their sum is right
};

// The bytes of a HomeLab's cassette (.htp), from its first file: zeros, A5h, a name, an address, a length, the memory
// and its sum. True if they are, and the first file is whole.
[[nodiscard]] bool is_homelab_htp(std::span<const std::uint8_t> image);

// Throws TapeFormatError where there is not one file. A last file that was cut off is given with what there is of it.
[[nodiscard]] std::vector<HomelabFile> read_homelab_htp(std::span<const std::uint8_t> image);

// The tape as every HomeLab reads it, a block for each file.
[[nodiscard]] std::vector<TapeBlock> homelab_tape_blocks(std::span<const std::uint8_t> image);

} // namespace vitrine::devices
