// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <utility>

namespace vitrine::devices {

// The 128 bytes AMSDOS puts in front of an Amstrad CPC's files, but for plain text.
struct AmsdosHeader {
  std::uint8_t type = 0; // bit 0 protected; bits 1-3: 0 BASIC, 1 machine code, 2 a screen, 3 text
  std::uint16_t load = 0;
  std::uint32_t length = 0; // of what follows it
  std::uint16_t start = 0;
};
[[nodiscard]] bool amsdos_has_header(std::span<const std::uint8_t> d);
// `d` must have one.
[[nodiscard]] AmsdosHeader read_amsdos_header(std::span<const std::uint8_t> d);
[[nodiscard]] std::string amsdos_name(std::span<const std::uint8_t> d); // "NAME.EXT"
// The same in the directory's form: eight characters and three, padded.
[[nodiscard]] std::pair<std::string, std::string> amsdos_name_parts(std::span<const std::uint8_t> d);

} // namespace vitrine::devices
