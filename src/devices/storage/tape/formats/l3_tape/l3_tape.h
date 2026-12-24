// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

// A Hitachi Basic Master Level 3's cassette as a .l3 file keeps it: the bytes as the machine writes them, leaders and
// all.
[[nodiscard]] bool is_l3_tape(std::span<const std::uint8_t> image);
// Plays it at 600 baud, a tape block for each of its files. Throws TapeFormatError.
[[nodiscard]] std::vector<TapeBlock> read_l3_tape(std::span<const std::uint8_t> image);

// What the first header says of its file.
struct L3File {
  enum class Kind : std::uint8_t { Basic = 0, Data = 1, MachineCode = 2 };

  std::string name; // eight characters at most
  Kind kind = Kind::Basic;
};
[[nodiscard]] std::optional<L3File> l3_tape_file(std::span<const std::uint8_t> image);

// A file of the tape: the bytes of its data records together.
struct L3TapeFile {
  std::string name;
  std::uint8_t kind = 0; // an L3File::Kind, or a number the BASIC doesn't use
  std::vector<std::uint8_t> data;
  std::string problem; // what is wrong with it, if anything
};
[[nodiscard]] std::vector<L3TapeFile> l3_tape_files(std::span<const std::uint8_t> image);

} // namespace vitrine::devices
