// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::vic20 {

// A program file's contents: its name (PETSCII), where it loads, and its bytes.
struct ProgramFile {
  std::string name;
  std::uint16_t load = 0;
  std::vector<std::uint8_t> data;
};

// Where BASIC programs start on the VIC-20, by the RAM it has: $0401 with the 3K expansion, $1201 with 8K or more
// in BLK1 (the screen moves to $1000), else $1001. A program saved at one of these is BASIC (relocatable).
[[nodiscard]] bool is_basic_start(std::uint16_t address);

// PRG (by its extension), P00 (by extension and header) or T64 (by its header).
[[nodiscard]] bool is_program_file(std::span<const std::uint8_t> image, std::string_view name);
// The files in one: a PRG's or P00's one, a T64's each in turn. Throws std::runtime_error for anything else.
[[nodiscard]] std::vector<ProgramFile> program_files(std::span<const std::uint8_t> image, std::string_view name);

// What the tape slot plays, as pulses in the machine's cycles: a TAP's own (a VIC-20 TAP's at its clock, a C64
// TAP's scaled), or program files saved as the KERNAL saves them (BASIC at a BASIC start as relocatable, the rest
// at their address). Throws std::runtime_error for anything else.
[[nodiscard]] std::vector<std::uint32_t> tape_pulses(std::span<const std::uint8_t> image, std::string_view name,
                                                     std::uint32_t cpu_hz);

// A 35-track D64 holding program files, as the 1541's DOS writes them (the disk named "VITRINE"), for loading them
// from a disk.
[[nodiscard]] std::vector<std::uint8_t> program_disk(std::span<const ProgramFile> files);

} // namespace vitrine::cores::vic20
