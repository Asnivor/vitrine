// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"
#include "emu/services.h"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::cores::m5 {

// The Sord M5's .cas: the bytes the monitor writes to tape (a 16-byte header of "SORDM5" and a note, then the tape's
// logical byte stream: a run of blocks, each a 32-byte-plus name header, its data and a checksum, for the monitor's
// save routine). The tape itself is not in the file, so the signal is made the way the monitor makes it (the save
// routine's timing at &163A, read from the monitor ROM):
//   - FSK: a 1 bit toggles every D, a 0 bit every 2D (D from the ROM's delay at &7019, ~560 T-states);
//   - a block: a long leader of 1 bits, then each byte framed as a start bit (0), its eight bits least
//     significant first, and a stop bit (1).
// A block starts at each &48 &1F (the monitor's header mark), each with its own leader.
[[nodiscard]] bool is_m5_cas(std::span<const std::uint8_t> data);
[[nodiscard]] std::vector<devices::TapeBlock> read_m5_cas(std::span<const std::uint8_t> data,
                                                          double half_one_tstates);
// One side of a cassette kept as a file for each program, whose names start with their numbers ("12_NAME.BF.cas"): the
// whole side as one .cas, so that a program finds the parts that it loads after itself. Nothing when they aren't that.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> join_m5_cas(std::span<const emu::NamedFile> files);

} // namespace vitrine::cores::m5
