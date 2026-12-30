// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Fabio Priuli, Angelo Salese
// Derived from: MAME @ db241df3f0 src/devices/bus/a800/cart/{rom,bbsb,a5200_supercart}.cpp (what the boards answer
// with) Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Vitrine's own class, which tells the
// boards apart from a file's contents.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::atari5200 {

// What is in the slot, at 4000h to BFFFh.
class Cartridge {
public:
  enum class Board {
    None,
    OneChip,   // 4K to 16K, over and over from 8000h
    TwoChips,  // 16K of which each half is there twice
    Whole,     // 32K
    BountyBob, // 40K: two windows of 4K, and 8K that stay
    Super,     // 64K to 512K in banks of 32K
  };

  // Throws std::runtime_error for a file that is no cartridge of this console's. It may have a CAR header.
  static void check(std::span<const std::uint8_t> file);

  void insert(std::span<const std::uint8_t> file);
  void reset();

  [[nodiscard]] Board board() const { return board_; }
  // As the processor or ANTIC reads it, which may change the banks, and as a debugger does. `floating` is what the bus
  // has where nothing answers.
  [[nodiscard]] std::uint8_t read(std::uint16_t address, std::uint8_t floating) {
    const std::uint8_t value = peek(address, floating);
    if (switches_) {
      touch(address);
    }
    return value;
  }
  void write(std::uint16_t address) {
    if (switches_) {
      touch(address);
    }
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address, std::uint8_t floating) const {
    const std::uint8_t* window = windows_[(address - kFirst) / kWindow % kWindows];
    return window != nullptr ? window[address % kWindow] : floating;
  }

  [[nodiscard]] std::span<std::uint8_t> rom() { return rom_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint16_t kFirst = 0x4000;
  static constexpr std::size_t kWindow = 0x1000;
  static constexpr std::size_t kWindows = 8;

  void touch(std::uint16_t address);
  void map();
  [[nodiscard]] const std::uint8_t* at(std::size_t offset) const { return rom_.data() + offset % rom_.size(); }

  std::vector<std::uint8_t> rom_;
  Board board_ = Board::None;
  bool switches_ = false;
  bool fixed_first_ = false;                            // where Bounty Bob's 8K that stay are in the file
  std::array<const std::uint8_t*, kWindows> windows_{}; // from the banks (not state)
  std::array<std::uint8_t, 2> banks_{};
};

} // namespace vitrine::cores::atari5200
