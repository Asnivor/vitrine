// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::sc3000 {

// Whether the bytes are an SC-3000 .bit tape: a text run of '0', '1' and ' ' (bit periods and gaps).
[[nodiscard]] bool is_bit_tape(std::span<const std::uint8_t> data);

// An SC-3000 cassette image in the deck's 3.5 MHz timebase: the .bit text format, or WAV and CSW through the
// shared readers.
[[nodiscard]] std::vector<devices::TapeBlock> read_cassette(std::span<const std::uint8_t> image);

} // namespace vitrine::cores::sc3000
