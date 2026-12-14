// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::super80 {

// A Super-80 quickload image (the `.ql` files in TOSEC, and the `.bin` quickloads): a short header, the file's
// name ended by &1A, four zero bytes, the last address in little-endian and then the memory image from &0000
// through that address. The program starts at &0000.
struct QuickloadImage {
  std::string name;
  std::vector<std::uint8_t> memory; // loaded at &0000
};

[[nodiscard]] bool is_super80_quickload(std::span<const std::uint8_t> data);
// Throws std::runtime_error with a message for the user on a malformed image.
[[nodiscard]] QuickloadImage read_super80_quickload(std::span<const std::uint8_t> data);

} // namespace vitrine::cores::super80
