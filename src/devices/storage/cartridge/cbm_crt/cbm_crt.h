// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::devices {

// A Commodore cartridge's .crt, as VICE defines it: a heading of 64 bytes, then a CHIP packet for each ROM.
struct CrtChip {
  std::uint16_t type = 0; // 0 ROM, 1 RAM, 2 flash, 3 EEPROM
  std::uint16_t bank = 0;
  std::uint16_t address = 0;
  std::span<const std::uint8_t> data; // in the image it was read from
};
struct CrtFile {
  std::string_view machine;         // "C64", "C128", "CBM2", "VIC20" or "C264", from the heading
  std::uint16_t type = 0;           // the hardware, numbered for each machine
  bool exrom = false, game = false; // the C64's lines, true if pulled low
  std::string name;
  std::size_t header = 0x40; // its heading's length
  std::vector<CrtChip> chips;
  bool cut_short = false; // a packet runs past the file's end, and isn't in `chips`
};

// `machine` as in CrtFile; empty for any.
[[nodiscard]] bool is_crt(std::span<const std::uint8_t> image, std::string_view machine = {});
// `image` must be one.
[[nodiscard]] CrtFile read_crt(std::span<const std::uint8_t> image);

// What the hardware is called; empty if it has no such number.
[[nodiscard]] std::string_view crt_type_name(std::string_view machine, int type);

} // namespace vitrine::devices
