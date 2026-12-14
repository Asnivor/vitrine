// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::cgenie {

// A Colour Genie .cas image: the bytes of a tape with no timing, as MAME's cgen_cas.cpp reads them.
// Three forms exist: with the "Colour Genie - Virtual Tape File" header, with the 255-byte &AA
// leader, and bare (starting at the &66 sync byte). Each bit is two samples at 2400 Hz: the level
// changes at every bit boundary and again in the middle of a 1, so a 0 is a 1200 Hz cycle and a 1 a
// 2400 Hz one. One tape block, in 3.5 MHz T-states.
[[nodiscard]] bool is_cgenie_cas(std::span<const std::uint8_t> data);
[[nodiscard]] std::vector<devices::TapeBlock> read_cgenie_cas(std::span<const std::uint8_t> data);

} // namespace vitrine::cores::cgenie
