// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Robbbert
// Derived from: MAME @ db241df3f0
//               src/lib/formats/mbee_cas.cpp (with src/mame/ausnz/mbee.cpp, mbee.h, mbee_m.cpp, mbee_v.cpp)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::microbee {

// The Microbee's TAP: a null-terminated ID string ("MBEE" or "TAP_DGOS_MBEE"), then any number of
// programs. Each has a leader of zero bytes, an 18-byte header (name, type, length, load and execute
// addresses, speed), and the program with a checksum byte after each 256-byte block. Its signal is
// FSK: a 1 is two (1200 baud) or eight (300 baud) cycles of 2400 Hz, a 0 one or four cycles of
// 1200 Hz, with a start bit, eight data bits and two stop bits. The header is always at 300 baud,
// the program at the speed its header byte gives (non-zero: 1200 baud). The wave is MAME's
// mbee_cas.cpp (BSD-3-Clause, Robbbert), written out as periods in 3.5 MHz T-states.
[[nodiscard]] bool is_microbee_tap(std::span<const std::uint8_t> data);
[[nodiscard]] std::vector<devices::TapeBlock> read_microbee_tap(std::span<const std::uint8_t> data);

} // namespace vitrine::cores::microbee
