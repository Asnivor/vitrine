// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

// A file on a tape of the Sol-20's (SOLOS, CUTER): a header of sixteen bytes, then the data in blocks of 256, the last
// one shorter, each with its check after it.
struct CutsTapeFile {
  std::string name;        // up to five characters
  std::uint8_t type = 0;   // with the high bit set, a file that isn't a program to run
  std::uint16_t size = 0;  // what the header says
  std::uint16_t load = 0;  // where it goes
  std::uint16_t start = 0; // where it starts
  std::vector<std::uint8_t> data;
  int bad_blocks = 0;     // blocks whose check is wrong
  bool cut_short = false; // the image ends before the file does
};

// The check SOLOS puts after a header and each block.
[[nodiscard]] std::uint8_t cuts_tape_check(std::span<const std::uint8_t> bytes);

// SVT, the text format of the Solace emulator (J. Battle): a line for each stretch of tone or silence, each file's
// header, and its bytes in hexadecimal.
[[nodiscard]] bool is_svt(std::span<const std::uint8_t> image);
[[nodiscard]] std::vector<CutsTapeFile> svt_files(std::span<const std::uint8_t> image);

// The signal of an SVT image, one block for each file. Throws TapeFormatError if there is nothing on it.
[[nodiscard]] std::vector<TapeBlock> read_svt(std::span<const std::uint8_t> image);

} // namespace vitrine::devices
