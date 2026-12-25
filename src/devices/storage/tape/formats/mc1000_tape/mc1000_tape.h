// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

// A program on a CCE MC-1000's tape (README.md).
struct Mc1000TapeFile {
  std::vector<std::uint8_t> raw_name; // without its carriage return
  std::uint16_t start = 0;
  std::uint16_t end = 0; // the address after the last byte
  std::vector<std::uint8_t> data;

  [[nodiscard]] bool is_basic() const; // LOAD reads it; TLOAD the others
  [[nodiscard]] std::string name() const; // empty when it isn't text
};

[[nodiscard]] bool is_mc1000_cas(std::span<const std::uint8_t> image);
// Throws TapeFormatError for anything else.
[[nodiscard]] Mc1000TapeFile read_mc1000_cas(std::span<const std::uint8_t> image);
[[nodiscard]] std::vector<TapeBlock> mc1000_tape_blocks(std::span<const std::uint8_t> image);

// The first program in a tape's signal, as far as it goes.
[[nodiscard]] std::optional<Mc1000TapeFile> decode_mc1000_tape(const std::vector<TapeBlock>& blocks);

} // namespace vitrine::devices
