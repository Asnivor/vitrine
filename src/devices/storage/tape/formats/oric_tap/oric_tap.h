// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

// The Oric's .TAP: the bytes the ROM's CSAVE writes, as they are on the tape, without the signal. Each file is
// a run of &16 sync bytes, &24, a 9-byte header (two unused bytes, the type: bit 7 machine code, bit 6 an
// array; the autorun flag, non-zero to run; the end and the start address, high byte first; an unused byte),
// the name and its 0, and the end - start + 1 bytes of the program. Files follow one another.
struct OricTapFile {
  std::size_t offset = 0;        // where its header starts in the image (after the &24)
  std::uint8_t type = 0;
  std::uint8_t autorun = 0;
  std::uint16_t start = 0, end = 0;
  std::string name;
  std::vector<std::uint8_t> header;  // the 9 header bytes, as on the tape
  std::vector<std::uint8_t> data;    // the program (as many bytes as the image has, up to end - start + 1)
  [[nodiscard]] bool machine_code() const { return (type & 0x80) != 0; }
};

// Whether the image looks like an Oric tape: it starts with sync bytes and the &24 follows them.
[[nodiscard]] bool is_oric_tap(std::span<const std::uint8_t> image);
// The files found in the image (a damaged tail is skipped).
[[nodiscard]] std::vector<OricTapFile> parse_oric_tap(std::span<const std::uint8_t> image);

// The image as the ROM would have written it (BASIC 1.0 and 1.1 write the same), one block for each file,
// in 3.5 MHz T-states. The ROM times the signal with T1 free-running on PB7: each bit two half-cycles, the
// first 210 us and the second 210 us for a 1 or 418 us for a 0 (the fast encoding; the slow one, CSAVE ,S,
// isn't recorded in a .TAP, which loads in the fast). A byte is a 0 start bit, eight data bits from bit 0, an
// odd parity bit and three 1 stop bits, after one more short half-cycle (the ROM's wait for T1 before each
// byte). Before each file: half a second of silence and the 259 sync bytes CSAVE writes; between the header and
// the program, the six half-cycles of the ROM's 1.28 ms pause; after the file, a second of silence.
[[nodiscard]] std::vector<TapeBlock> read_oric_tap(std::span<const std::uint8_t> image);

} // namespace vitrine::devices
