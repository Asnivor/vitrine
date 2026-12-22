// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::z1013 {

// A program with the header most of the machine's software carries ("Headersave", also @S in the later monitors). The
// files are named .z80 or .z13: 32 header bytes (load, end and start address, the type letter at 12, three &D3 bytes,
// a 16-character name), then the memory itself.
struct Program {
  std::uint16_t load = 0;
  std::uint16_t end = 0;   // the last address, inclusive
  std::uint16_t start = 0; // 0: none
  char type = ' ';         // 'C' machine code, 'B' BASIC, 'I' information, 'T' text...
  std::string name;
  std::vector<std::uint8_t> header; // the 32 bytes
  std::vector<std::uint8_t> data;
};

[[nodiscard]] bool is_headersave(std::span<const std::uint8_t> image);
// A .tap of the KC 85 family's format, which some of the machine's newer software comes in: a "KC-TAPE by AF" header,
// then numbered 128-byte records.
[[nodiscard]] bool is_kc_tap(std::span<const std::uint8_t> image);
// Reads either; throws devices::TapeFormatError.
[[nodiscard]] Program read_program(std::span<const std::uint8_t> image, std::string_view name);

// The signal the monitor writes for the program: the header as a block at &00E0, then the memory in blocks of 32
// bytes. Each block is a leader of long half waves, two separators, the block's address, 16 words and their sum; a
// 1 bit is one half wave and a 0 bit two of half the length. `cpu_mhz` is the machine it is for: the monitor times the
// tape in CPU loops, so a 1 MHz machine's tapes run at half the speed of the others'.
[[nodiscard]] std::vector<devices::TapeBlock> tape_blocks(const Program& program, int cpu_mhz);

} // namespace vitrine::cores::z1013
