// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/x86/core/x86_core.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <vector>

// A CPU of the X86Core family with nothing but memory and recorded ports, for the tests.
namespace vitrine::x86_tests {

template <devices::X86Model kModel>
class FlatBench {
public:
  using Cpu = devices::X86Core<FlatBench, kModel>;

  explicit FlatBench(std::uint32_t bytes = 1U << 21) : cpu(*this), memory(bytes) {}

  void place(std::uint32_t address, std::initializer_list<int> bytes) {
    for (const int byte : bytes) {
      memory[address++] = static_cast<std::uint8_t>(byte);
    }
  }
  [[nodiscard]] std::uint16_t word(std::uint32_t address) { return read16(address); }
  [[nodiscard]] std::uint32_t dword(std::uint32_t address) { return read32(address); }

  // ---- the Link ----
  devices::X86Page page(std::uint32_t address) {
    if (!direct || address + 0x1000 > memory.size()) {
      return {};
    }
    return {memory.data() + address, address + 0x1000 > writable ? nullptr : memory.data() + address, wait_states};
  }
  std::uint8_t read8(std::uint32_t address) { return address < memory.size() ? memory[address] : std::uint8_t{0xFF}; }
  std::uint16_t read16(std::uint32_t address) {
    return static_cast<std::uint16_t>(read8(address) | (read8(address + 1) << 8));
  }
  std::uint32_t read32(std::uint32_t address) {
    return read16(address) | (static_cast<std::uint32_t>(read16(address + 2)) << 16);
  }
  void write8(std::uint32_t address, std::uint8_t value) {
    if (address < memory.size() && address < writable) {
      memory[address] = value;
    }
  }
  void write16(std::uint32_t address, std::uint16_t value) {
    write8(address, static_cast<std::uint8_t>(value));
    write8(address + 1, static_cast<std::uint8_t>(value >> 8));
  }
  void write32(std::uint32_t address, std::uint32_t value) {
    write16(address, static_cast<std::uint16_t>(value));
    write16(address + 2, static_cast<std::uint16_t>(value >> 16));
  }
  std::uint8_t in8(std::uint16_t) { return 0x5A; }
  std::uint16_t in16(std::uint16_t) { return 0x5A5A; }
  std::uint32_t in32(std::uint16_t) { return 0x5A5A5A5A; }
  void out8(std::uint16_t port, std::uint8_t value) { out32(port, value); }
  void out16(std::uint16_t port, std::uint16_t value) { out32(port, value); }
  void out32(std::uint16_t port, std::uint32_t value) {
    last_port = port;
    last_value = value;
    if (on_out) {
      on_out(port, value);
    }
  }
  std::uint8_t interrupt_acknowledge() {
    cpu.set_intr(false);
    return acknowledged_vector;
  }
  void shutdown() { ++shutdowns; }
  devices::X87* coprocessor() { return fpu ? &*fpu : nullptr; }

  Cpu cpu;
  std::vector<std::uint8_t> memory;
  std::uint32_t writable = 0xFFFFFFFF; // memory from here on is ROM
  bool direct = true;                  // give the CPU its pages
  std::uint8_t wait_states = 0;
  std::uint8_t acknowledged_vector = 0x20;
  std::uint16_t last_port = 0;
  std::uint32_t last_value = 0;
  int shutdowns = 0;
  std::optional<devices::X87> fpu; // none, unless a test puts one in
  std::function<void(std::uint16_t, std::uint32_t)> on_out;
};

} // namespace vitrine::x86_tests
