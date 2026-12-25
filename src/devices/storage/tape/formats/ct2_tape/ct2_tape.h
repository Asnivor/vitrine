// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

// A file on a TK2000's or MPF-II's tape (README.md).
struct Ct2File {
  std::string name;
  std::uint8_t pieces = 0; // the number of its last piece
  std::uint16_t start = 0;
  std::uint16_t end = 0; // the last byte's address
  std::vector<std::uint8_t> data;
};

[[nodiscard]] bool is_ct2(std::span<const std::uint8_t> image);
[[nodiscard]] std::vector<Ct2File> ct2_files(std::span<const std::uint8_t> image);
// Throws TapeFormatError for anything else.
[[nodiscard]] std::vector<TapeBlock> ct2_tape_blocks(std::span<const std::uint8_t> image);

} // namespace vitrine::devices
