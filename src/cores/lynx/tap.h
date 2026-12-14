// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::lynx {

// The Camputers Lynx's .tap: the bytes of each file on the tape with no timing (the format PALE and Jynx use).
// A file is a run of zero bytes (the lead-in), an &A5 sync byte, then - when the program has a name - a
// quoted name and a type letter, a second lead-in and sync, and finally the data. The signal is made as the
// machine records it (MAME's camplynx_cas.cpp):
//   - each byte is eight bits, most significant first, with no start or stop bits;
//   - a 1 is four samples high then four low, a 0 two high then two low;
//   - the sample rate is 4000 Hz on the 48K and 96K, 8000 Hz on the 128K.
// A block keeps each file's bytes (its name and data) for the tape panel; the periods are the signal the ROM's
// loader reads.
[[nodiscard]] bool is_lynx_tap(std::span<const std::uint8_t> data);
// `sample_rate`: 4000 or 8000 (the model's tape speed).
[[nodiscard]] std::vector<devices::TapeBlock> read_lynx_tap(std::span<const std::uint8_t> data, int sample_rate);

} // namespace vitrine::cores::lynx
