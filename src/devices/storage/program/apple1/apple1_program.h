// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::devices {

// A program for the Apple 1, as one or more blocks of memory (README.md).
struct Apple1Program {
  struct Block {
    std::uint16_t load = 0;
    std::vector<std::uint8_t> data;
  };
  std::vector<Block> blocks;
  std::optional<std::uint16_t> run; // where a text says to start it ("300R")
};

// Reads a snapshot ("LOAD:", the address, "DATA:", the bytes) or the text its user would type into the Woz Monitor
// ("0300: A9 00 20 EF FF" and, to start it, "0300R"). Throws std::runtime_error for anything else.
[[nodiscard]] Apple1Program read_apple1_program(std::span<const std::uint8_t> image);
[[nodiscard]] bool is_apple1_snapshot(std::span<const std::uint8_t> image);

} // namespace vitrine::devices
