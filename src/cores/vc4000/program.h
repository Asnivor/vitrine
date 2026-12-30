// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace vitrine::cores::vc4000 {

// A program for the memory of a 2650 with a monitor: the TV Games Computer's and the Hobby Module's.
struct Program {
  std::uint16_t address = 0;
  std::uint16_t start = 0;
  std::span<const std::uint8_t> bytes;
};

// A .tvc has a 2, where it goes, where it starts, and its bytes.
inline std::optional<Program> read_tvc(std::span<const std::uint8_t> image) {
  constexpr std::uint8_t kMark = 2;
  constexpr std::size_t kHeader = 5;
  if (image.size() <= kHeader || image[0] != kMark) {
    return std::nullopt;
  }
  const auto word = [&](std::size_t at) { return static_cast<std::uint16_t>(image[at] << 8 | image[at + 1]); };
  return Program{word(1), word(3), image.subspan(kHeader)};
}

} // namespace vitrine::cores::vc4000
