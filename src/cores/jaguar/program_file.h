// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::jaguar {

// What a file holds that goes in where a cartridge does. A whole cartridge (.j64) is started by the boot ROM, which
// checks its first 8K. The other kinds haven't those, and were sent to a console by a development kit that started
// them itself:
//
//   .rom  a cartridge without its first 8K
//   .cof  COFF, as Atari's linker made it: each part says where it goes
//   .abs  the same, or Atari's older "absolute" file (601Bh), or nothing but the program
//   .jag  for the Jaguar Server: one piece, where it goes and where it starts
//
// The beginning of the file tells them apart, and only where it says nothing does the name.
struct ProgramFile {
  struct Piece {
    std::uint32_t address = 0;
    std::vector<std::uint8_t> bytes;
  };
  std::vector<std::uint8_t> cartridge; // from 800000h on
  std::vector<Piece> memory;           // what goes into the DRAM
  std::optional<std::uint32_t> start;  // none: the boot ROM starts the cartridge
};

// Throws std::runtime_error, in words for the user, when it can't be one.
[[nodiscard]] ProgramFile read_program_file(std::span<const std::uint8_t> image, const std::string& name);

} // namespace vitrine::cores::jaguar
