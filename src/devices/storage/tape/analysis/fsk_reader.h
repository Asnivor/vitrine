// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// The bytes on a recording of the Kansas City family (what FskWriter writes): a 1 is the higher of two tones and a 0 the
// lower, and each byte is a 0, its bits from the lowest, and a 1. Times are in the tape formats' clock of 3.5 MHz.
struct FskTones {
  int short_half_wave = 729; // 2400 Hz
  int long_half_wave = 1458; // 1200 Hz
  int bit = 5833;            // 600 baud
  bool inverted = false;     // a 1 is the lower tone
};

// What isn't a byte is passed over, so noise at the start does no harm. At most `limit` bytes are read.
[[nodiscard]] std::vector<std::uint8_t> read_fsk(std::span<const TapeBlock> tape, const FskTones& tones, std::size_t limit);

} // namespace vitrine::devices
