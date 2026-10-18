// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices::cbm_tape {

// The Commodore KERNAL's tape format (the C64's and VIC-20's ROM loader), as pulses: each pulse the time
// between two falling edges of the datasette's read line, in CPU cycles.
// - Three pulse lengths: short, medium and long (TAP values $30, $42 and $56 at 8 cycles a unit).
// - A byte is a marker (long, medium), its eight bits from bit 0 (a 0 short then medium, a 1 medium then
//   short), and a check bit making the nine odd.
// - A record is a leader of short pulses, a countdown ($89 down to $81; $09 down to $01 in the repeat), the
//   payload, the XOR of the payload, and an end marker (long, short). Each record comes twice, 79 short
//   pulses apart, and a trailer of 78 short pulses ends the repeat.
// - A file is a header record (192 bytes: its type, start and end address, 16 characters of name in PETSCII
//   padded with spaces, then spaces) after a long leader ($6A00 pulses), then a data record (the program)
//   after a shorter one ($1A00).

inline constexpr int kShort = 0x30 * 8, kMedium = 0x42 * 8, kLong = 0x56 * 8;

enum class FileType : std::uint8_t {
  Relocatable = 1,  // a BASIC program: loaded at the start of BASIC (LOAD "NAME")
  Program = 3,      // loaded at its own address (LOAD "NAME",1,1)
  SeqHeader = 4,    // a data file's header
  EndOfTape = 5,
};

// A whole file as the KERNAL's SAVE writes it, pulses in cycles; `gap_cycles` of silence follow the header's
// records (one long pulse) before the data's leader.
[[nodiscard]] std::vector<std::uint32_t> encode_file(std::string_view petscii_name, FileType type,
                                                     std::uint16_t start, std::span<const std::uint8_t> data,
                                                     std::uint32_t gap_cycles);

// A record found in pulses (cycles), as the KERNAL would read it.
struct Record {
  std::size_t first_pulse = 0;  // where its countdown begins
  bool repeat = false;          // the second copy ($09 countdown)
  std::vector<std::uint8_t> payload;
  bool checksum_ok = false;
};
// Every record in the pulses (each copy). Pulse lengths are told apart by the PAL timings' midpoints scaled
// by `speed` (a tape recorded fast or slow: 1.0 is nominal).
[[nodiscard]] std::vector<Record> decode(std::span<const std::uint32_t> pulses, double speed = 1.0);

// A header record's fields, if `payload` is one.
struct Header {
  FileType type;
  std::uint16_t start = 0, end = 0;
  std::string name;  // shown in ASCII (PETSCII letters and digits as such, others '?')
};
[[nodiscard]] std::optional<Header> header(std::span<const std::uint8_t> payload);

} // namespace vitrine::devices::cbm_tape
