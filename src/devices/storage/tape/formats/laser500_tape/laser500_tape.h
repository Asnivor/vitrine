// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::devices {

// A program on a Laser 350's, 500's or 700's tape (README.md).
struct Laser500TapeFile {
  static constexpr std::uint8_t kBasic = 0xF0;
  static constexpr std::uint8_t kMemory = 0xF1;

  std::uint8_t type = kBasic;
  std::string name;
  std::uint16_t start = 0;
  std::uint16_t end = 0; // the address after the last byte
  std::vector<std::uint8_t> data;
  bool sum_right = false;
};

inline constexpr std::uint16_t kLaser500Program = 0x8995; // where BASIC keeps it

[[nodiscard]] bool is_laser500_cas(std::span<const std::uint8_t> image);
// A program without a heading: a first line of BASIC at &8995.
[[nodiscard]] bool is_laser500_program(std::span<const std::uint8_t> image);

[[nodiscard]] std::vector<Laser500TapeFile> laser500_tape_files(std::span<const std::uint8_t> image);
// Either form as a tape; a program goes on it under `name`. Throws TapeFormatError for anything else.
[[nodiscard]] std::vector<TapeBlock> laser500_tape_blocks(std::span<const std::uint8_t> image, std::string_view name);

} // namespace vitrine::devices
