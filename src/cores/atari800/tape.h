// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/tape_block.h"
#include "emu/services.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::atari800 {

// A tape for the 410/1010 program recorder (docs/atari800.md, Tapes). The recorder demodulates the tape's two tones
// (5327 Hz for a 1, 3995 Hz for a 0) into the data bits it puts on SIO DATA IN, so the deck plays that bit stream: a
// CAS file's records as their bytes at their baud rate (start bit, eight data bits, stop bit) after each record's
// gap of steady mark tone, its FSK chunks as their recorded tone lengths; a WAV recording demodulated by tone
// length. Periods are in the tape deck's 3.5 MHz T-states.
[[nodiscard]] std::vector<devices::TapeBlock> tape_blocks(std::span<const std::uint8_t> image, const std::string& name,
                                                          std::uint32_t cpu_hz);
[[nodiscard]] bool is_cas(std::span<const std::uint8_t> image);
// The tape's records, for the tape panel (an OS record's 128 data bytes; a file's first record named as the boot
// file it is).
[[nodiscard]] std::vector<emu::TapeDeckStatus::Block> tape_block_details(const devices::TapeDeck& deck);

}  // namespace vitrine::cores::atari800
