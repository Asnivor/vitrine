// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// A Hitachi S1's cassettes as text files keep them (README.md): a .l3b has a character for each bit, a .l3c one for the
// signal's level at each of 4800 moments in a second.

// Whether it is a .l3b that begins with a file's header.
[[nodiscard]] bool is_s1_bits(std::span<const std::uint8_t> image);
// Whether it has the characters of a .l3c and no others.
[[nodiscard]] bool is_s1_levels(std::span<const std::uint8_t> image);

// Both throw TapeFormatError. A block of the first goes from one silence to the next.
[[nodiscard]] std::vector<TapeBlock> read_s1_bits(std::span<const std::uint8_t> image);
[[nodiscard]] std::vector<TapeBlock> read_s1_levels(std::span<const std::uint8_t> image);

} // namespace vitrine::devices
