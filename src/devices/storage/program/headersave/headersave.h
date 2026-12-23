// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::devices {

// A program with the header most of the machine's software carries ("Headersave", also @S in the later monitors). The
// files are named .z80 or .z13: 32 header bytes (load, end and start address, the type letter at 12, three &D3 bytes,
// a 16-character name), then the memory itself.
struct HeadersaveProgram {
  std::uint16_t load = 0;
  std::uint16_t end = 0;   // the last address, inclusive
  std::uint16_t start = 0; // 0: none
  char type = ' ';         // 'C' machine code, 'B' BASIC, 'I' information, 'T' text...
  std::string name;
  std::vector<std::uint8_t> header; // the 32 bytes
  std::vector<std::uint8_t> data;
};

[[nodiscard]] bool is_headersave(std::span<const std::uint8_t> image);
// A .tap of the KC 85 family's format, which some of the machine's newer software comes in: a "KC-TAPE by AF" header,
// then numbered 128-byte records.
[[nodiscard]] bool is_z1013_kc_tap(std::span<const std::uint8_t> image);
// Reads either; throws TapeFormatError.
[[nodiscard]] HeadersaveProgram read_headersave(std::span<const std::uint8_t> image, std::string_view name);

} // namespace vitrine::devices
