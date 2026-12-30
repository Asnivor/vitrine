// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// AltPro's SMK-512: a floppy controller for the Elektronika BK with a ROM of 4K, 512K of memory and a connector for a hard
// disk. A register, which is the floppy controller's too, puts one of sixteen pages of 32K at 100000 in one of eight ways.
//
// Derived from: bk-catalog emulator/src/peripherals/controllers/SmkMemoryManager.js @ 4504ce81b3,
//   Copyright (c) 2026 Ivan "VDM" Kalininskiy (GPL-3.0), which follows bkemu-android's SmkMemoryManager.java
//   @ ecbba45dcb, Copyright (C) 2021 Victor Antonovich (GPL-3.0-or-later)
#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::cores::bk {

class Smk512 {
public:
  static constexpr std::size_t kRam = 0x80000;
  static constexpr std::size_t kSegment = 0x1000;
  static constexpr std::size_t kSegments = 8; // from 100000 on
  static constexpr std::uint16_t kRegisters = 0177000; // from here on the computer's own

  // What a segment holds: one of the 128 of the board's memory, or one of these.
  static constexpr int kMachine = -1; // what the computer has there
  static constexpr int kNothing = -2;
  static constexpr int kRom = -3;

  explicit Smk512(bool bk11) : bk11_(bk11) { reset(); }

  void reset() { layout_ = kStart, armed_ = false; }
  // The register at 177130. Whether the memory has changed.
  bool write_control(std::uint16_t value);

  [[nodiscard]] int segment(std::size_t index) const;
  [[nodiscard]] bool write_protected(std::size_t segment) const { return segment == 0 && mode() == kHalt10; }

  // From 177000 on are the computer's registers, and in two of the ways the board's ROM or memory between them.
  [[nodiscard]] bool reads_registers(std::uint16_t address) const;
  // In two others what is written to the registers goes into the board's memory as well.
  [[nodiscard]] bool shadows_registers() const { return mode() == kHalt10 || mode() == kHalt11; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kModeMask = 0160;
  static constexpr int kStart = 0160;
  static constexpr int kStandard10 = 060;
  static constexpr int kAllRam10 = 0120;
  static constexpr int kAllRam = 020;
  static constexpr int kStandard11 = 0140;
  static constexpr int kAllRam11 = 040;
  static constexpr int kHalt10 = 0100;
  static constexpr int kHalt11 = 0;

  [[nodiscard]] int mode() const { return layout_ & kModeMask; }
  [[nodiscard]] int page() const;

  bool bk11_;
  std::uint16_t layout_ = kStart;
  bool armed_ = false; // the last word had the pattern that announces a new layout
};

} // namespace vitrine::cores::bk
