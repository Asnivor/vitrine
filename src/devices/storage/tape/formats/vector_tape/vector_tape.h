// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::devices {

// The Vector-06C's cassette recordings, which both hold a byte as eight bits, the highest first, and a bit as two
// halves of opposite levels: a 1 is low then high, a 0 high then low.
//
// A program for the boot ROM: 256-byte blocks, each of eight checked lines. `start_page` is where it loads (&0100
// for nearly all of them, 0 for a .r0m). `name` goes into every block's header.
[[nodiscard]] std::vector<TapeBlock> vector_boot_tape(std::span<const std::uint8_t> program, std::uint8_t start_page,
                                                      std::string_view name);
// BASIC 2.5's program, as it writes it with CSAVE. The image is a .cas (the bytes after the first synchronising one)
// or a .bas (the program alone, as in memory).
[[nodiscard]] std::vector<TapeBlock> vector_basic_tape(std::span<const std::uint8_t> image, std::string_view name);

} // namespace vitrine::devices
