// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::cores::exl100 {

// Exelvision's .k7 cassette image: the tape's bytes as sent, each byte most significant bit first,
// every bit two cycles of the tape tone (a 0 is 1225 Hz, a 1 is 2450 Hz, four half-periods each),
// from the 0x55 leader at the start to the last block's last byte. The TOSEC [K7] images are this.
[[nodiscard]] bool is_exelvision_k7(std::span<const std::uint8_t> image);

// The image as one deck block, timed in 3.5 MHz tape T-states (the half-periods 1429 and 714).
[[nodiscard]] std::vector<devices::TapeBlock> read_exelvision_k7(std::span<const std::uint8_t> image);

// A clean EXL 100 recording written back as the byte-stream .k7 format. A damaged recording has no file.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> write_exelvision_k7(std::span<const devices::TapeBlock> blocks);

} // namespace vitrine::cores::exl100
