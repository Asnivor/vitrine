// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::apf {

// What is in the cartridge socket, which has the CPU's whole bus. A game is up to 8K at 8000h; BASIC has 4K or 6K more
// at 6800h; Space Destroyers brings 1K of RAM, at 9800h above its 6K.
class Cartridge {
public:
  static constexpr std::uint16_t kLow = 0x6800;
  static constexpr std::uint16_t kHigh = 0x8000;
  static constexpr std::size_t kLowSize = 0x1800;
  static constexpr std::size_t kHighSize = 0x2000;

  // Throws std::runtime_error for an image that is no cartridge.
  static void check(std::span<const std::uint8_t> image);
  // An empty image takes the cartridge out.
  void insert(std::span<const std::uint8_t> image);

  // `address` is within 6800h-9FFFh.
  [[nodiscard]] std::uint8_t read(std::uint16_t address) const;
  void write(std::uint16_t address, std::uint8_t value);

  void clear_ram() { ram_.fill(0); }
  void sync_state(emu::StateArchive& archive);

private:
  std::vector<std::uint8_t> low_;  // from 6800h; empty: nothing there
  std::vector<std::uint8_t> high_; // from 8000h
  std::array<std::uint8_t, 0x400> ram_{};
  bool has_ram_ = false;
};

} // namespace vitrine::cores::apf
