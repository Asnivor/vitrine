// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

// A file on a tape, as the list at the image's start or its own heading has it.
struct OraoFile {
  std::string name;   // in UTF-8
  bool basic = false; // else a piece of memory
  int address = 0;    // of the memory
  std::size_t first_bit = 0; // where its leader starts in the image
  std::size_t bits = 0;
};

// The bits of an Orao's cassette: whole bytes behind a list of their files, or as they were heard, without one.
[[nodiscard]] bool is_orao_tap(std::span<const std::uint8_t> image);

// Throws TapeFormatError.
[[nodiscard]] std::vector<OraoFile> read_orao_tap(std::span<const std::uint8_t> image);

// The tape, a block for each file.
[[nodiscard]] std::vector<TapeBlock> orao_tape_blocks(std::span<const std::uint8_t> image);

} // namespace vitrine::devices
