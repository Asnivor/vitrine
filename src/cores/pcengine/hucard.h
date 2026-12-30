// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::pcengine {

// The card decodes the first megabyte of the HuC6280 physical address space.
// ROM is reconstructed from the slot on load. The remaining board state is mutable.
class HuCard {
public:
  enum class Board { Plain, Fighter, Populous, Tennokoe };
  static constexpr int kWindow = 0x80000;
  static constexpr int kMaximum = 5 * kWindow;

  void insert(std::span<const std::uint8_t> image);
  std::uint8_t read(std::uint32_t address) const;
  void write(std::uint32_t address, std::uint8_t value);
  void select(Board board);
  HuCard() { ram_.fill(0xff); }

  std::vector<std::uint8_t> rom_;
  // The host loads one save per machine before insertion. Keep the two PCBs separate.
  static constexpr int kTennokoeBase = 32768;
  std::array<std::uint8_t, kTennokoeBase + 8192> ram_{};
  Board board_ = Board::Plain;
  bool usa_ = false;
  bool supergrafx_ = false;
  int bank_ = 0;
  bool locked_ = true, dirty_ = false;
};
} // namespace vitrine::cores::pcengine
