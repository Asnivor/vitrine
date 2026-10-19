// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/c64/tape_media.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::c64 {

// A 35-track D64 holding program files, as the 1541's DOS would write them: the BAM at 18/0 (the disk named
// "VITRINE"), the directory from 18/1, and each file's blocks from track 1 outward (track 18 left to the
// directory), each block's first two bytes the next block's track and sector. The files keep their names and their
// load addresses (each file's first two bytes), so LOAD"*",8,1 loads the first where it belongs.
[[nodiscard]] std::vector<std::uint8_t> program_disk(std::span<const ProgramFile> files);

} // namespace vitrine::cores::c64
