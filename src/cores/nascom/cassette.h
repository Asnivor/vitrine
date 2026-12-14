// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::nascom {

// One logical block of TOSEC's Nascom .cas image: a 256-byte page (or the last, shorter one) with
// the monitor tape loader's address, block count, page length and checksums, as seen in the
// archives' .cas files.
struct CasBlock {
  std::uint16_t address = 0;
  std::uint8_t number = 0;
  std::uint8_t length_byte = 0;  // 0 means 256 bytes
  std::uint8_t header_checksum = 0;
  std::uint8_t data_checksum = 0;
  std::vector<std::uint8_t> data;
};

// Reads TOSEC's .cas image: each record has the sync FF FF FF FF, a five-byte header (address low,
// address high, length where 0 is 256, block number counting down, and the sum of those four
// bytes), the data and the sum of the data bytes. The file's leading name/comment area and
// trailing auto-run command are ignored; the records are the tape blocks.
//
// Throws devices::TapeFormatError if no valid record is found.
[[nodiscard]] std::vector<CasBlock> read_cas(std::span<const std::uint8_t> image);

// The blocks as the signal the Nascom's cassette interface makes, in the tape framework's 3.5 MHz
// T-states: each block a separate TapeBlock. The Nascom 1 writes each byte 8N1 at 244 baud, a one
// as a 1953.125 Hz square wave and a zero as a steady high level; the Nascom 2 uses Kansas City
// FSK (2400 Hz for a one, 1200 Hz for a zero) at 1200 or 300 baud. The stream is the monitor's
// record bytes: the four FF sync bytes, the five header bytes, the data and the data checksum.
[[nodiscard]] std::vector<devices::TapeBlock> cas_to_tape(const std::vector<CasBlock>& blocks, bool nascom2,
                                                         bool baud1200);

// Encodes a serial byte stream into one TapeBlock's pulse periods using the same modulation (used
// by the cassette recorder's round-trip tests and by cas_to_tape).
void append_serial(devices::TapeBlock& block, std::span<const std::uint8_t> bytes, bool nascom2, bool baud1200);

} // namespace vitrine::cores::nascom
