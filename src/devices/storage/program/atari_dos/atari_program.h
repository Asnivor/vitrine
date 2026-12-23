// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::devices {

// An Atari 8-bit program (.xex, .com, .exe, .obx), as Atari DOS keeps them: &FFFF, then segments of a start address, an
// end address and the bytes. A segment may have an &FFFF of its own in front.
struct AtariProgram {
  struct Segment {
    std::uint16_t start = 0;
    std::span<const std::uint8_t> data; // in the file it was read from
  };
  std::vector<Segment> segments;
  std::optional<std::uint16_t> run; // what the program puts in RUNAD
  std::vector<std::uint16_t> inits; // and in INITAD, to be called while it loads
  bool cut_short = false;           // the last segment doesn't have all its bytes
};
[[nodiscard]] bool is_atari_program(std::span<const std::uint8_t> file);
[[nodiscard]] AtariProgram read_atari_program(std::span<const std::uint8_t> file);

} // namespace vitrine::devices
