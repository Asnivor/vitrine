// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// One logical block of TOSEC's Nascom .cas image: a 256-byte page (or the last, shorter one) with
// the monitor tape loader's address, block count, page length and checksums, as seen in the
// archives' .cas files.
struct NascomCasBlock {
  std::uint16_t address = 0;
  std::uint8_t number = 0;
  std::uint8_t length_byte = 0; // 0 means 256 bytes
  std::uint8_t header_checksum = 0;
  std::uint8_t data_checksum = 0;
  std::vector<std::uint8_t> data;
};

// Reads TOSEC's .cas image: each record has the sync FF FF FF FF, a five-byte header (address low,
// address high, length where 0 is 256, block number counting down, and the sum of those four
// bytes), the data and the sum of the data bytes. The file's leading name/comment area and
// trailing auto-run command are ignored; the records are the tape blocks.
//
// Throws TapeFormatError if no valid record is found.
[[nodiscard]] std::vector<NascomCasBlock> read_nascom_cas(std::span<const std::uint8_t> image);

} // namespace vitrine::devices
