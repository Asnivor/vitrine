// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::devices {

// A Hitachi Basic Master's cassette as a .bin file keeps it: the bytes as the machine writes them, each record after a
// leader of FFh.
[[nodiscard]] bool is_bmjr_tape(std::span<const std::uint8_t> image);
// Plays it as the machine records it, a tape block for each record. Throws TapeFormatError.
[[nodiscard]] std::vector<TapeBlock> read_bmjr_tape(std::span<const std::uint8_t> image);

// What the first record says of the file.
struct BmjrFile {
  std::string name;           // six characters at most
  char type = 0;              // 'B' machine code, 'S' BASIC
  std::uint16_t address = 0;  // where it begins
};
[[nodiscard]] std::optional<BmjrFile> bmjr_tape_file(std::span<const std::uint8_t> image);

// A file of the tape, put together from its records.
struct BmjrTapeFile {
  BmjrFile file;
  std::uint16_t start = 0; // what the last record says of machine code
  std::vector<std::uint8_t> data;
  std::string problem; // what is wrong with it, if anything
};
[[nodiscard]] std::vector<BmjrTapeFile> bmjr_tape_files(std::span<const std::uint8_t> image);

// A program for the machine as Motorola's S-records, a .s file: its S1 lines' bytes and its S9 line's address.
struct SRecordProgram {
  std::uint16_t address = 0; // of the lowest byte
  std::uint16_t start = 0;
  std::vector<std::uint8_t> data;
};
[[nodiscard]] bool is_s_record_program(std::span<const std::uint8_t> image);
[[nodiscard]] SRecordProgram read_s_record_program(std::span<const std::uint8_t> image);

// The bytes of the tape that the monitor's P command would write of a program.
[[nodiscard]] std::vector<std::uint8_t> bmjr_tape_of(const SRecordProgram& program, std::string_view name);

} // namespace vitrine::devices
