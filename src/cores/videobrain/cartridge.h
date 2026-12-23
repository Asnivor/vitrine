// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::videobrain {

// What is in the cartridge socket: ROM at 1000h-1FFFh, and on five boards more of it, or 1K of RAM.
class Cartridge {
public:
  // Throws std::runtime_error for an image that is no cartridge.
  static void check(std::span<const std::uint8_t> image);
  // An empty image takes the cartridge out.
  void insert(std::span<const std::uint8_t> image);

  // `address` is within 1000h-1FFFh or 3000h-3FFFh.
  [[nodiscard]] std::uint8_t read(std::uint16_t address) const;
  void write(std::uint16_t address, std::uint8_t value);

  void power_on();
  void sync_state(emu::StateArchive& archive);

private:
  enum class Board : std::uint8_t {
    Plain,
    Timeshare,             // 2K of ROM, and RAM at 1800h
    MoneyMinder,           // 4K of ROM, and RAM at 3800h
    ComputationalLanguage, // 14K of ROM, 4K of it in banks at 3000h, and RAM at 1C00h
    InformationManager,    // 2K of ROM at 1000h and 4K at 3000h, and RAM at 1800h
  };
  static constexpr std::size_t kRamSize = 0x400;

  // The RAM's address range on this board; empty for a plain one.
  [[nodiscard]] bool is_ram(std::uint16_t address) const;

  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, kRamSize> ram_{};
  Board board_ = Board::Plain;
  std::uint8_t bank_ = 0; // of the Computational Language
};

} // namespace vitrine::cores::videobrain
