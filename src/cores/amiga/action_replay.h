// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2008, 2009 by Jakub Bednarski
// Copyright (C) 2026 Vitrine contributors
// Derived from: Minimig @ b2b4ac9113ebe459f96f45bdbc8dc4d314af19f9 FPGA/ActionReplay3.v (the cartridge's logic: its
//               memory map, registers, when it interrupts and when it lies over the chip RAM)

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::cores::amiga {

// Datel's Action Replay on an A500's or A2000's processor bus: a ROM at 400000 and RAM at 440000 that come into view
// when it interrupts the processor at level 7, which its button does, and a reset, and a breakpoint. As it does, its
// ROM lies over the chip RAM too, so that the interrupt's vector is its own.
class ActionReplay {
public:
  explicit ActionReplay(std::vector<std::uint8_t> rom); // 128 or 256 KB

  void reset(bool power); // power: its RAM is empty too
  void press_button();
  // Whether it holds the processor's interrupt lines at level 7.
  [[nodiscard]] bool interrupts() const { return interrupt_; }
  void acknowledge(); // the processor takes a level 7 interrupt

  // The processor's accesses, with where its program is. False: the cartridge has nothing to do with this one.
  bool read(std::uint32_t address, std::uint32_t pc, std::uint16_t& value);
  bool write(std::uint32_t address, std::uint32_t pc, std::uint16_t value, bool upper, bool lower);
  // A value on its way to a custom chip's register, from the processor or the Copper: the cartridge keeps them all, as
  // most can't be read back.
  void note_register(std::uint32_t address, std::uint16_t value) { registers_[address >> 1 & 0xFF] = value; }
  // What the debugger sees.
  [[nodiscard]] bool look(std::uint32_t address, std::uint16_t& value) const;

  void sync_state(emu::StateArchive& archive);

private:
  // Why it interrupted, which the ROM reads.
  enum Status : std::uint16_t { kButton = 0, kBreakpoint = 1, kReset = 3 };
  static constexpr std::uint32_t kBase = 0x400000, kEnd = 0x480000;
  static constexpr std::uint32_t kRamBase = 0x40000, kRamSize = 0x10000;
  static constexpr std::uint32_t kRegisters = 0x4F000, kRegistersEnd = 0x4F200;

  static bool inside(std::uint32_t address) { return address >= kBase && address < kEnd; }
  [[nodiscard]] std::uint16_t word(std::uint32_t offset) const;
  void hide_outside(std::uint32_t pc);
  void watch(std::uint32_t address, std::uint32_t pc);

  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint16_t, 256> registers_{};
  bool interrupt_ = false;
  bool active_ = false;      // between its interrupt and the ROM's word that it is done
  bool visible_ = false;     // that, and on until the program has left the ROM
  bool overlay_ = false;     // its ROM and RAM lie over the first 512 KB too, for reading
  bool after_reset_ = true;  // it hasn't interrupted since the reset
  std::uint8_t mode_ = 3;    // bit 1: the breakpoints are on
  std::uint16_t status_ = kReset;
};

} // namespace vitrine::cores::amiga
