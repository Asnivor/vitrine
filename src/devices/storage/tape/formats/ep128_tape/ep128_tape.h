// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// ep128emu's tape image (.tap), which the Enterprise's collections use: the recorder's sound as samples of 1 to 8 bits.
[[nodiscard]] bool is_ep128_tape(std::span<const std::uint8_t> data);

// The recording as one block of pulses. Throws TapeFormatError.
[[nodiscard]] std::vector<TapeBlock> read_ep128_tape(std::span<const std::uint8_t> data);

} // namespace vitrine::devices
