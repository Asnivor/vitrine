// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/program/cosmac/cosmac_program.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::devices {

// The program files of the machines with a CDP1869 and Comx's BASIC: the COMX-35's .comx, the Pecoms' .pecom and the
// TMC-600's .tmc600. All three have the same header, and their BASICs keep the same pointers at different addresses.
struct ComxFormat {
  std::string_view magic;   // the four letters after the first byte
  std::uint16_t variables;  // the page of BASIC's pointers
  std::uint16_t program;    // where a BASIC program goes
  std::uint16_t fm_program; // and one for F&M BASIC; 0: the machine has none
};
inline constexpr ComxFormat kComxFormat = {"COMX", 0x4200, 0x4400, 0x6700};
inline constexpr ComxFormat kPecomFormat = {"P-64", 0x0000, 0x0200, 0};
inline constexpr ComxFormat kTmc600Format = {"TMC6", 0x6100, 0x6300, 0};

struct ComxProgram {
  std::vector<CosmacBlock> blocks; // the program, and for a BASIC one its pointers
  bool basic = false;
  std::optional<std::uint16_t> start; // machine code's
};

[[nodiscard]] bool is_comx_program(std::span<const std::uint8_t> image, const ComxFormat& format);

// Reads one of these files, or Intel HEX. Throws std::runtime_error for anything else, or a file that is broken.
[[nodiscard]] ComxProgram read_comx_program(std::span<const std::uint8_t> image, const ComxFormat& format);

} // namespace vitrine::devices
