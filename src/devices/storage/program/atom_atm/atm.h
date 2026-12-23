// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace vitrine::devices {

// An Acorn Atom's .atm: a name of sixteen bytes, where it loads, where it runs, its length and the bytes.
struct AtmProgram {
  static constexpr std::uint16_t kBasic = 0xC2B2; // a BASIC program's run address: the ROM's RUN

  std::span<const std::uint8_t> name;
  std::uint16_t load = 0;
  std::uint16_t run = 0;
  std::span<const std::uint8_t> data;
};
[[nodiscard]] inline std::optional<AtmProgram> read_atm(std::span<const std::uint8_t> file) {
  constexpr std::size_t kHeader = 0x16;
  if (file.size() < kHeader) {
    return std::nullopt;
  }
  const auto word = [&](std::size_t at) { return static_cast<std::uint16_t>(file[at] | file[at + 1] << 8); };
  const std::size_t length = word(0x14);
  if (kHeader + length > file.size()) {
    return std::nullopt;
  }
  return AtmProgram{file.first(16), word(0x10), word(0x12), file.subspan(kHeader, length)};
}

} // namespace vitrine::devices
