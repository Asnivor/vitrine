// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/ngp/cartridge/flash.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// One of a Neo Geo Pocket cartridge's flash chips, of 512K, 1M or 2M: sectors of 64K, of which the last is in four
// parts of 32K, 8K, 8K and 16K. It does what it is told at once.
class NgpFlash {
public:
  static constexpr std::size_t kSmallest = 0x80000, kMiddle = 0x100000, kLargest = 0x200000;

  // Data of one of the three sizes, or none.
  void set_data(std::span<std::uint8_t> data);
  void power_on();
  [[nodiscard]] bool present() const { return !data_.empty(); }

  [[nodiscard]] std::uint8_t read(std::uint32_t address);
  [[nodiscard]] std::uint8_t look(std::uint32_t address) const; // without what reading does
  void write(std::uint32_t address, std::uint8_t value);

  void sync_state(emu::StateArchive& archive);

private:
  enum class Mode : std::uint8_t { Read, Identify, Program, Erased };

  struct Sector {
    std::size_t start = 0;
    std::size_t size = 0;
    unsigned number = 0;
  };
  [[nodiscard]] Sector sector_of(std::uint32_t address) const;
  [[nodiscard]] bool locked(const Sector& sector) const { return (locked_ >> sector.number & 1) != 0; }
  void command(std::uint32_t address, std::uint8_t value);
  void erase(std::uint32_t address);

  std::span<std::uint8_t> data_;
  Mode mode_ = Mode::Read;
  std::uint8_t keys_ = 0;    // how many of a command's writes have been seen
  std::uint64_t locked_ = 0; // a bit for each sector
};

} // namespace vitrine::devices
