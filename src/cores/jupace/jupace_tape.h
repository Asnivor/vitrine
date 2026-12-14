// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::jupace {

// Whether the image is the Ace's .tap: each block a two-byte little-endian length and that many bytes, after
// the 1A 00 signature (the format's own test, and MAME's).
[[nodiscard]] bool is_ace_tap(std::span<const std::uint8_t> data);

// A .tap as tape blocks: for each block, the two seconds of silence, the pilot tone (4096 cycles for a header,
// 512 for data), the sync, the block-type byte, the payload and the end mark, with the three seconds of
// silence after it. The signal is the same one MAME's wave filler makes (src/lib/formats/ace_tap.cpp), in the
// tape framework's 3.5 MHz T-states.
//
// Throws devices::TapeFormatError on a malformed file.
[[nodiscard]] std::vector<devices::TapeBlock> read_ace_tap(std::span<const std::uint8_t> data);

} // namespace vitrine::cores::jupace
