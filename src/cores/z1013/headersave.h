// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/program/headersave/headersave.h"
#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::z1013 {

using Program = devices::HeadersaveProgram;
using devices::is_headersave;
[[nodiscard]] inline Program read_program(std::span<const std::uint8_t> image, std::string_view name) {
  return devices::read_headersave(image, name);
}

// The signal the monitor writes for the program: the header as a block at &00E0, then the memory in blocks of 32
// bytes. Each block is a leader of long half waves, two separators, the block's address, 16 words and their sum; a
// 1 bit is one half wave and a 0 bit two of half the length. `cpu_mhz` is the machine it is for: the monitor times the
// tape in CPU loops, so a 1 MHz machine's tapes run at half the speed of the others'.
[[nodiscard]] std::vector<devices::TapeBlock> tape_blocks(const Program& program, int cpu_mhz);

} // namespace vitrine::cores::z1013
