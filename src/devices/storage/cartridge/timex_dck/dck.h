// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

inline constexpr std::size_t kDckChunk = 0x2000;

// A Timex Command Cartridge's .dck: for each bank a heading of nine bytes (its number, then what each of its eight 8K
// chunks is), then the chunks that have something in them.
struct DckChunk {
  enum class Type : std::uint8_t { Nothing, EmptyRam, Rom, Ram };
  std::uint8_t bank = 0;  // 0 the dock, 254 the EXROM, 255 the machine's own; others are no 2068's
  std::uint8_t index = 0; // 0 is at &0000, 1 at &2000...
  Type type = Type::Nothing;
  std::span<const std::uint8_t> data; // empty for EmptyRam
};

// Its chunks, without those that are nothing. Throws std::runtime_error.
[[nodiscard]] std::vector<DckChunk> read_dck(std::span<const std::uint8_t> image);

} // namespace vitrine::devices
