// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

// A National JR-200's cassette as a .cjr file keeps it: the bytes of its files' blocks, without leaders.
[[nodiscard]] bool is_cjr(std::span<const std::uint8_t> image);
// Plays it as the machine records it, a tape block for each of its files. Throws TapeFormatError.
[[nodiscard]] std::vector<TapeBlock> read_cjr(std::span<const std::uint8_t> image);

// A file of the tape: the bytes of its blocks together.
struct CjrFile {
  std::string name; // empty for one without a header, which only its own program loads
  bool machine_code = false;
  bool slow = false; // at 600 baud
  std::uint16_t address = 0;
  bool patches_system = false; // it writes below 0200h, where the ROM's hooks are: it starts itself
  std::vector<std::uint8_t> data;
  std::string problem; // what is wrong with it, if anything
};
[[nodiscard]] std::vector<CjrFile> cjr_files(std::span<const std::uint8_t> image);

} // namespace vitrine::devices
