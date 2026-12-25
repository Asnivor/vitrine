// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

// The Samsung SPC-1000's tapes (README.md): the bits on them, and the ROM's records in the bits.
struct Spc1000TapeFile {
  static constexpr std::uint8_t kBasic = 2;

  std::uint8_t type = 0;
  std::string name;
  std::uint16_t size = 0;
  std::uint16_t load = 0;
  std::uint16_t start = 0;
  std::vector<std::uint8_t> data;
  bool sum_right = true; // the heading's and the data's counts of ones both are
};

// Which of the three forms an image has: `.tap`, `.cas` or `.spc`.
enum class Spc1000TapeForm : std::uint8_t { None, Text, Packed, Program };
[[nodiscard]] Spc1000TapeForm spc1000_tape_form(std::span<const std::uint8_t> image);

// The tape's bits; throws TapeFormatError for an image in none of the forms.
[[nodiscard]] std::vector<std::uint8_t> spc1000_tape_bits(std::span<const std::uint8_t> image);
[[nodiscard]] std::vector<Spc1000TapeFile> spc1000_tape_files(std::span<const std::uint8_t> bits);

// For the tape deck: a block for each tone and what follows it.
[[nodiscard]] std::vector<TapeBlock> read_spc1000_tape(std::span<const std::uint8_t> image);

} // namespace vitrine::devices
