// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::newbrain {

// The memory of the NewBrain's expansion interface: 64K of RAM, 24K of ROM, and a register for each 8K of the
// processor's addresses that says which 8K of all this is seen there. Two sets of eight registers, so that a program
// and the system can each have their own.
//
// The registers hold their pages inverted. Pages 4 to 7 are the machine's upper half, &14 to &17 its RAM; 2 and 3 are
// the ROMs with the paged system, &18 to &1F the RAM. All this is described by MAME's expansion interface
// (src/devices/bus/newbrain/eim.cpp, BSD-3-Clause, Curt Coder), from which no code was taken.
class Expansion {
public:
  static constexpr std::size_t kPageSize = 0x2000;
  static constexpr std::size_t kRamSize = 0x10000;
  static constexpr std::size_t kRomSize = 3 * kPageSize; // pages 2, 3 and 4

  enum class Memory { Nothing, MachineRam, MachineRom, Ram, Rom, Card }; // Card: a further one's, with page 8
  struct Place {
    Memory memory = Memory::Nothing;
    std::size_t at = 0;
  };

  void power_on() {
    ram_.fill(0);
    pages_.fill(0xFF);
    reset();
  }
  void reset() { control_ = 0; }

  // Port &02, with the number of the register in the address: A15 to A13, and A12 for the second set.
  void write_page(std::uint16_t port, std::uint8_t value) {
    const std::size_t number = static_cast<std::size_t>(port >> 13) + ((port & 0x1000) != 0 ? kSetSize : 0);
    pages_[number] = static_cast<std::uint8_t>(~value);
  }
  // Port &FF with A8.
  void write_control(std::uint8_t value) { control_ = value; }

  [[nodiscard]] Place find(std::uint16_t address) const {
    if ((control_ & kPagingOn) != 0) {
      return find_in_set(address, (control_ & kSecondSet) != 0 ? 1 : 0);
    }
    constexpr std::size_t kFirstUpper = 4;
    const std::size_t block = address / kPageSize;
    return place(block < kFirstUpper ? kMachineRamPages + block : block, address % kPageSize);
  }
  // Through one set of registers, whether or not the processor's own accesses go through them now.
  [[nodiscard]] Place find_in_set(std::uint16_t address, int set) const {
    const std::size_t at = address / kPageSize + (set != 0 ? kSetSize : 0);
    return place(pages_[at] & kPageBits, address % kPageSize);
  }

  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] std::span<const std::uint8_t> ram() const { return ram_; }

  void sync_state(emu::StateArchive& archive) {
    archive.sync_array("expansion_ram", std::span(ram_));
    archive.sync_array("expansion_pages", std::span(pages_));
    archive.sync("expansion_control", control_);
  }

private:
  static constexpr std::size_t kSetSize = 8;
  static constexpr std::uint8_t kPageBits = 0x7F;
  static constexpr std::uint8_t kPagingOn = 0x01;
  static constexpr std::uint8_t kSecondSet = 0x04;

  static constexpr std::size_t kMachineRamPages = 0x14;

  [[nodiscard]] static Place place(std::size_t page, std::size_t offset) {
    if (page >= kMachineRamPages && page < kMachineRamPages + 4) {
      return {Memory::MachineRam, (page - kMachineRamPages) * kPageSize + offset};
    }
    if (page >= 0x18 && page < 0x20) {
      return {Memory::Ram, (page - 0x18) * kPageSize + offset};
    }
    if (page >= 2 && page <= 4) {
      return {Memory::Rom, (page - 2) * kPageSize + offset};
    }
    if (page > 4 && page < 8) {
      return {Memory::MachineRom, (page - 5) * kPageSize + offset};
    }
    if (page == 8) {
      return {Memory::Card, offset};
    }
    return {};
  }

  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint8_t, 2 * kSetSize> pages_{};
  std::uint8_t control_ = 0;
};

} // namespace vitrine::cores::newbrain
