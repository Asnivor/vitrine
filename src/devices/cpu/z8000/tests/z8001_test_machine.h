// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/z8000/z8001.h"

#include <array>
#include <cstdint>
#include <initializer_list>
#include <vector>

namespace vitrine::test {

// A Z8001 with memory in its first two segments, each of 64K, and everything it does with ports written down.
struct Z8001TestMachine {
  struct PortWrite {
    std::uint16_t port;
    std::uint16_t value;
    bool special;
    bool operator==(const PortWrite&) const = default;
  };

  Z8001TestMachine() : cpu(*this) {}

  // Starts a program at `start` in segment 0, with the status area at 0800.
  void run_from(std::uint16_t fcw, std::uint16_t start, std::initializer_list<std::uint16_t> program) {
    put(2, {fcw, 0x8000, start});
    put(start, program);
    cpu.power_on();
  }
  void put(std::uint32_t address, std::initializer_list<std::uint16_t> words) {
    for (const auto word : words) {
      write_word(devices::Z8000Space::Data, address, word);
      address += 2;
    }
  }
  [[nodiscard]] std::uint16_t word(std::uint32_t address) const {
    return static_cast<std::uint16_t>(memory[index(address)] << 8 | memory[index(address) + 1]);
  }
  // One instruction's clocks.
  std::int64_t step() {
    const auto before = cpu.cycles();
    cpu.step();
    return cpu.cycles() - before;
  }

  // ---- the processor's link ----
  std::uint16_t read_word(devices::Z8000Space, std::uint32_t address) const { return word(address); }
  std::uint8_t read_byte(devices::Z8000Space, std::uint32_t address) const { return memory[index(address)]; }
  void write_word(devices::Z8000Space, std::uint32_t address, std::uint16_t value) {
    memory[index(address)] = static_cast<std::uint8_t>(value >> 8);
    memory[index(address) + 1] = static_cast<std::uint8_t>(value);
  }
  void write_byte(devices::Z8000Space, std::uint32_t address, std::uint8_t value) { memory[index(address)] = value; }
  std::uint16_t input_word(std::uint16_t, bool) const { return port_value; }
  std::uint8_t input_byte(std::uint16_t port, bool) const {
    return static_cast<std::uint8_t>((port & 1) == 0 ? port_value >> 8 : port_value);
  }
  void output_word(std::uint16_t port, bool special, std::uint16_t value) { writes.push_back({port, value, special}); }
  void output_byte(std::uint16_t port, bool special, std::uint8_t value) { writes.push_back({port, value, special}); }
  std::uint16_t acknowledge(devices::Z8000Acknowledge which) {
    acknowledged.push_back(which);
    return identifier;
  }
  void instruction(std::uint32_t) {}

  [[nodiscard]] static std::size_t index(std::uint32_t address) { return address & 0x1'FFFF; }

  std::vector<std::uint8_t> memory = std::vector<std::uint8_t>(0x2'0000);
  std::uint16_t port_value = 0;
  std::uint16_t identifier = 0;
  std::vector<PortWrite> writes;
  std::vector<devices::Z8000Acknowledge> acknowledged;
  devices::Z8001<Z8001TestMachine> cpu;
};

} // namespace vitrine::test
