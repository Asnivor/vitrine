// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::cores::atarist {

// Atari BLiTTER. Each call to transfer owns one four-cycle bus slot.
// The CPU reports its own transfers to arbitrate non-HOG bursts.
class Blitter {
public:
  enum Register {
    kSourceX = 0x20,
    kSourceY = 0x22,
    kSource = 0x24,
    kFirst = 0x28,
    kMiddle = 0x2a,
    kLast = 0x2c,
    kDestinationX = 0x2e,
    kDestinationY = 0x30,
    kDestination = 0x32,
    kWidth = 0x36,
    kHeight = 0x38,
    kHop = 0x3a,
    kLop = 0x3b,
    kControl = 0x3c,
    kSkew = 0x3d
  };
  std::uint8_t read(int reg) const { return registers_[reg]; }
  void write(int reg, std::uint8_t data);
  bool busy() const { return (registers_[kControl] & 0x80) != 0; }
  bool owns_bus() const { return busy() && cpu_slots_ == 0; }
  void cpu_access();
  void transfer(std::span<std::uint8_t> ram, std::span<const std::uint8_t> rom = {}, unsigned rom_base = 0);
  void sync_state(emu::StateArchive& archive);

private:
  enum class Phase { Start, Source, Destination, Write };
  int word(int reg) const;
  unsigned address(int reg) const;
  void set_word(int reg, int value);
  void increment(int reg, int step);
  int combine() const;

  std::array<std::uint8_t, 64> registers_{};
  unsigned buffer_ = 0;
  unsigned bus_word_ = 0;
  int destination_ = 0;
  int mask_ = 0;
  int width_ = 0;
  int slots_ = 0;
  int cpu_slots_ = 0;
  Phase phase_ = Phase::Start;
};
} // namespace vitrine::cores::atarist
