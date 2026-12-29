// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::studio2 {

// Which addresses a console leaves to its cartridge.
enum class Socket : std::uint8_t {
  Rca,     // 0400-07FF in place of the console's own games, and 0C00-0FFF
  Toshiba, // 0800-0FFF, beside them
};

// A cartridge: pages of ROM. A file is either what the ROMs hold, from the socket's first address on, or an ST2 file,
// which says for each page where it goes.
class Cartridge {
public:
  // Throws if it isn't one for `socket`.
  static void check(std::span<const std::uint8_t> image, Socket socket);

  void insert(std::span<const std::uint8_t> image, Socket socket); // an empty one takes it out
  [[nodiscard]] bool answers(std::uint16_t address) const { return pages_[address >> 8]; }
  // Only where it answers.
  [[nodiscard]] std::uint8_t read(std::uint16_t address) const { return rom_[address % rom_.size()]; }

private:
  static constexpr std::size_t kEnd = 0x1000;

  std::array<std::uint8_t, kEnd> rom_{};
  std::bitset<256> pages_;
};

} // namespace vitrine::cores::studio2
