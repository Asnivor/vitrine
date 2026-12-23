// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

// An Orion-128's file for its ORDOS (.bru, .ord, .ori, or in an .rko tape): eight letters of name, the address it runs
// at, its length, four bytes of attributes and the bytes.
struct OrdosProgram {
  std::uint16_t load = 0;
  std::vector<std::uint8_t> data;
  std::string name;
};
// Throws std::runtime_error.
[[nodiscard]] OrdosProgram read_ordos_program(std::span<const std::uint8_t> image);

} // namespace vitrine::devices
