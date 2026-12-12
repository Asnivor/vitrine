// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::c16 {

// A C16 TAP image ("C16-TAPE-RAW"): the C16 and Plus/4's tapes, as recorded by the tape tools and VICE.
// - Its pulses count the TED's single clock (half the CPU's double clock: PAL 886.7 kHz, NTSC 894.9 kHz), a byte
//   a pulse in units of 8, a 0 followed by a 3-byte count for a long one.
// - Version 1 gives whole waves (each split into two equal halves); version 2 half waves, each its own level, as
//   the C16's KERNAL reads both edges.
[[nodiscard]] bool is_c16_tap(std::span<const std::uint8_t> image);
// The image's half waves, in the machine's double-clock cycles at `double_clock_hz` (scaled by time when it was
// recorded on the other standard). Throws devices::TapeFormatError.
[[nodiscard]] std::vector<std::uint32_t> c16_tap_half_waves(std::span<const std::uint8_t> image, double double_clock_hz);
// Half waves as a deck's blocks: alternating levels, the T-states chosen so that the deck's scaling
// (double_clock_hz / 3.5 MHz) gives each back to the cycle, a new block at each gap of a tenth of a second or more.
[[nodiscard]] std::vector<devices::TapeBlock> c16_tape_blocks(std::span<const std::uint32_t> half_waves,
                                                              double double_clock_hz);
// A C16 TAP (version 2) of the deck's blocks as they now stand (a recording written back).
[[nodiscard]] std::vector<std::uint8_t> write_c16_tap(std::span<const devices::TapeBlock> blocks, double double_clock_hz,
                                                      bool ntsc);

} // namespace vitrine::cores::c16
