// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// H8T: the characters of a Heath H8 or H88 cassette, one after another, as the computer's serial chip had them.
//
// A record begins with 32 synchronisation characters and a start character, then its type and its length.
[[nodiscard]] bool is_h8t(std::span<const std::uint8_t> image);

// Its signal as Heath's interfaces record it, in the Kansas City standard: 300 baud, a 1 eight cycles of 2400 Hz, a 0
// four of 1200 Hz, a start bit and a stop bit to each character. Throws TapeFormatError.
[[nodiscard]] std::vector<TapeBlock> read_h8t(std::span<const std::uint8_t> image);

} // namespace vitrine::devices
