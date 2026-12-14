// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::aquarius {

// A Mattel Aquarius .caq tape image as the deck's blocks. The file is the bytes the Aquarius's CLOAD reads, with
// no timing in it: MAME's aquarius_caq.cpp plays each byte as an asynchronous serial frame at 900 baud for a 0
// and 1800 baud for a 1, two cycles of a sine wave per bit. Here each bit becomes four half-cycles of the deck's
// signal (a start bit 0, the eight data bits MSB first, and two stop bits 1), in 3.5 MHz T-states.
[[nodiscard]] std::vector<devices::TapeBlock> read_caq(std::span<const std::uint8_t> image, std::string name);

} // namespace vitrine::cores::aquarius
