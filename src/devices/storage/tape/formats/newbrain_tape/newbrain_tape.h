// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::devices {

// A Grundy NewBrain's tape as a .bas or .dat file keeps it: the blocks as the machine writes them, one after another,
// the file's name first. Files put end to end are the files of one tape.
[[nodiscard]] bool is_newbrain_tape(std::span<const std::uint8_t> image);

// Plays them as the machine records them, a tape block for each. Throws TapeFormatError.
[[nodiscard]] std::vector<TapeBlock> read_newbrain_tape(std::span<const std::uint8_t> image);

// A BASIC program as a NewBrain's disk keeps it, a .nbb file: its lines from the first byte to the last, filled up with
// zeros to a multiple of 128 bytes.
[[nodiscard]] bool is_newbrain_program(std::span<const std::uint8_t> image);

// The tape that a SAVE of the program under this name records. Throws TapeFormatError.
[[nodiscard]] std::vector<TapeBlock> read_newbrain_program(std::span<const std::uint8_t> image, std::string_view name);

} // namespace vitrine::devices
