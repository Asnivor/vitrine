// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// A Grundy NewBrain's tape as a .bas or .dat file keeps it: the blocks as the machine writes them, one after another,
// the file's name first. Files put end to end are the files of one tape.
[[nodiscard]] bool is_newbrain_tape(std::span<const std::uint8_t> image);

// Plays them as the machine records them, a tape block for each. Throws TapeFormatError.
[[nodiscard]] std::vector<TapeBlock> read_newbrain_tape(std::span<const std::uint8_t> image);

} // namespace vitrine::devices
