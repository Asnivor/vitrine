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

// The Exidy Sorcerer's `.tape` (and `.tap`): the bytes its monitor's SAVE and BASIC's CSAVE send to the tape, with no
// timing. A file is a leader of zeros, a 1, a 16-byte header and its check; then another leader, a 1, and the data in
// blocks of 256 bytes (the last may be shorter), each with its check after it.
struct SorcererFile {
  std::string name;        // up to five characters
  std::uint8_t type = 0;   // &C2 is a BASIC program saved by CSAVE; the machine's own files may have any
  std::uint16_t load = 0;  // where it goes
  std::uint16_t start = 0; // where it starts by itself; 0: it doesn't
  std::vector<std::uint8_t> data;
  int bad_blocks = 0;     // blocks whose check is wrong
  bool cut_short = false; // the image ends before the file does
  std::size_t begin = 0;  // where it is in the image, its leader included
  std::size_t end = 0;

  // BASIC keeps its programs at &01D5, whatever saved them.
  [[nodiscard]] bool basic() const { return load == 0x01D5; }
};

// The check of the monitor's tape blocks.
[[nodiscard]] std::uint8_t sorcerer_tape_check(std::span<const std::uint8_t> bytes);

// Whether it starts with such a file (a few stray bytes may come first).
[[nodiscard]] bool is_sorcerer_tape(std::span<const std::uint8_t> image);
[[nodiscard]] std::vector<SorcererFile> sorcerer_tape_files(std::span<const std::uint8_t> image);

// The signal the machine's cassette interface makes of it at 1200 baud, one block for each file. Throws TapeFormatError
// if there is no file in it.
[[nodiscard]] std::vector<TapeBlock> read_sorcerer_tape(std::span<const std::uint8_t> image);

} // namespace vitrine::devices
