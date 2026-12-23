// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::primo {

// One recording as the ROM writes it: records, each behind a leader of its own. The first holds the name, the last
// ends the file. A record is its type, its number in BCD, what the type holds, and a sum of all but the type.
struct TapeFile {
  std::string name;
  std::vector<std::vector<std::uint8_t>> records;
};

// Reads the emulators' tape files: .ptp, which holds the records themselves, for any number of files, and .pri, which
// holds a program's parts by address. Throws devices::TapeFormatError.
[[nodiscard]] std::vector<TapeFile> read_tape_files(std::span<const std::uint8_t> image, std::string_view name);

// The signal of the ROM's SAVE: silence, a leader for the file, and each record behind 96 bytes of ones.
[[nodiscard]] std::vector<devices::TapeBlock> tape_blocks(const std::vector<TapeFile>& files);

} // namespace vitrine::cores::primo
