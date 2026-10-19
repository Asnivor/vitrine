// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::c64 {

// What the tape slot plays, as pulses in the machine's cycles:
// - a TAP image: its own pulses;
// - a PRG (a program file: its load address, then the bytes): saved to tape as the KERNAL saves it, under
//   its file name (BASIC's own type when it loads at $0801, else a program that loads at its address);
// - a T64 (a container of such files): each file in turn.
// Played from the tape, a PRG or T64 is LOADed by the C64's own KERNAL; it can also be put in memory directly or
// served from a disk (the "Program files" setting: decision 21). Throws std::runtime_error for an image that is none
// of these.
// A program file's contents: its name (PETSCII), where it loads, and its bytes.
struct ProgramFile {
  std::string name;
  std::uint16_t load = 0;
  std::vector<std::uint8_t> data;
};

// PRG (by its extension), P00 (by extension and header) or T64 (by its header).
[[nodiscard]] bool is_program_file(std::span<const std::uint8_t> image, std::string_view name);
// The files in one: a PRG's or P00's one, a T64's each in turn. Throws std::runtime_error for anything else.
[[nodiscard]] std::vector<ProgramFile> program_files(std::span<const std::uint8_t> image, std::string_view name);

[[nodiscard]] std::vector<std::uint32_t> tape_pulses(std::span<const std::uint8_t> image, std::string_view name,
                                                     std::uint32_t cpu_hz);

} // namespace vitrine::cores::c64
