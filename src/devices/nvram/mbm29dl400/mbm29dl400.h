// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/ws/cartridge/flash.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Fujitsu's MBM29DL400TC: 512K of flash in fourteen sectors with small ones towards its end, on a bus of eight bits or
// sixteen. It does what it is told at once.
class Mbm29dl400 {
public:
  static constexpr std::size_t kSize = 0x80000;

  void set_data(std::span<std::uint8_t> data) { data_ = data; }
  void power_on();

  // A byte, which `word` says is half of a word.
  [[nodiscard]] std::uint8_t read(std::uint32_t address, bool word) const;
  // Whether it gives something else than what is stored.
  [[nodiscard]] bool answers() const { return identifies_ || quick_; }
  void write(std::uint32_t address, std::uint8_t value);

  void sync_state(emu::StateArchive& archive);

private:
  void erase(std::uint32_t address);

  std::span<std::uint8_t> data_;
  std::uint8_t unlocked_ = 0; // how much of the key has been seen
  bool identifies_ = false;
  bool programs_ = false;
  bool erases_ = false;
  bool quick_ = false; // programs without the key
};

} // namespace vitrine::devices
