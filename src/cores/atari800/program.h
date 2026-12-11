// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::atari800 {

// An executable (XEX/COM/EXE/OBX, Atari DOS's binary load format: $FFFF, then segments of a start and end address
// and the bytes) as a disk that boots it (docs/atari800.md, Programs): Vitrine's own boot loader in sectors 1-3,
// which reads the file from sector 4 on through the OS's disk routine, stores each segment, calls INITAD after a
// segment that sets it and jumps through RUNAD at the end. The program loads at the drive's speed, as it would from
// a DOS disk. Throws std::runtime_error for a file that isn't a program. Returns an ATR image.
[[nodiscard]] std::vector<std::uint8_t> program_disk(std::span<const std::uint8_t> file, const std::string& name);
[[nodiscard]] bool is_program(std::span<const std::uint8_t> file);

}  // namespace vitrine::cores::atari800
