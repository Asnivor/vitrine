// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/x86/x86_common.h"

#include <cstdint>
#include <initializer_list>
#include <vector>

namespace vitrine::x86_tests {

namespace x86 = devices::x86;

// Memory, ports and the lines in, for a CPU with the 8086's bus. Cpu is its class template over the Link.
template <template <class> class Cpu>
struct Board808x {
  Cpu<Board808x> cpu{*this};
  std::vector<std::uint8_t> memory = std::vector<std::uint8_t>(1 << 20);
  std::vector<std::uint8_t> ports = std::vector<std::uint8_t>(1 << 16);
  int wait_states = 0;
  int waited = 0;
  int hold_clocks = 0; // until another bus master gives the bus back
  std::uint8_t vector = 0x20;
  int acknowledges = 0;
  int escapes = 0;
  int locks = 0;

  void bus_start(x86::BusCycle, std::uint32_t, bool) { waited = 0; }
  bool ready() { return waited++ >= wait_states; }
  std::uint16_t bus_read(x86::BusCycle kind, std::uint32_t address, bool word) {
    if (kind == x86::BusCycle::kInterruptAcknowledge) {
      ++acknowledges;
      return vector;
    }
    const auto& space = kind == x86::BusCycle::kIoRead ? ports : memory;
    const std::uint32_t low = space[address];
    return static_cast<std::uint16_t>(word ? low | (static_cast<std::uint32_t>(space[address + 1]) << 8) : low);
  }
  void bus_write(x86::BusCycle kind, std::uint32_t address, std::uint16_t value, bool word) {
    auto& space = kind == x86::BusCycle::kIoWrite ? ports : memory;
    space[address] = static_cast<std::uint8_t>(value);
    if (word) {
      space[address + 1] = static_cast<std::uint8_t>(value >> 8);
    }
  }
  void tick() {
    if (hold_clocks > 0 && --hold_clocks == 0) {
      cpu.set_hold(false);
    }
  }
  void lock(bool active) { locks += active ? 1 : 0; }
  void escape(std::uint8_t, std::uint8_t, std::uint32_t) { ++escapes; }

  void load(std::uint32_t address, std::initializer_list<int> bytes) {
    for (const int value : bytes) {
      memory[address++] = static_cast<std::uint8_t>(value);
    }
  }
  void start(std::uint16_t segment, std::uint16_t offset) {
    cpu.segments = {0, segment, 0, 0};
    cpu.regs[cpu.kSp] = 0x1000;
    cpu.start_at(segment, offset);
  }
};

} // namespace vitrine::x86_tests
