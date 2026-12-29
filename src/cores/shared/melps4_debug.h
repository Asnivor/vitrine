// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cpu_debug.h"
#include "devices/cpu/melps4/melps4_disassembler.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {

// The debugger's services over a processor of the MELPS 4 family. Its addresses are of words.
template <class Cpu>
class Melps4Debug final : public CpuDebug {
public:
  Melps4Debug(Cpu& cpu, const std::int64_t& cycles) : cpu_(cpu), cycles_(cycles) {}

  [[nodiscard]] std::uint32_t place(std::uint16_t address) const { return address; }
  // The program as bytes, two to a word with the low one first.
  [[nodiscard]] std::vector<std::uint8_t> listing() const {
    std::vector<std::uint8_t> bytes;
    for (std::size_t at = 0; at < Cpu::kRomWords; ++at) {
      const std::uint16_t word = cpu_.peek_rom(static_cast<std::uint16_t>(at));
      bytes.push_back(static_cast<std::uint8_t>(word & 0xFF));
      bytes.push_back(static_cast<std::uint8_t>(word >> 8));
    }
    return bytes;
  }

  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    return {{"PC", cpu_.next_address(), 11},
            {"A", cpu_.a(), 4},
            {"B", cpu_.b(), 4},
            {"DP", cpu_.data_pointer(), 7},
            {"C", cpu_.carry() ? 1u : 0u, 1}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    if (name == "PC") {
      cpu_.set_next_address(static_cast<std::uint16_t>(value & 0x7FF));
    } else if (name == "A") {
      cpu_.set_a(static_cast<std::uint8_t>(value & 0xF));
    } else if (name == "B") {
      cpu_.set_b(static_cast<std::uint8_t>(value & 0xF));
    } else if (name == "DP") {
      cpu_.set_data_pointer(static_cast<std::uint8_t>(value & 0x7F));
    } else if (name == "C") {
      cpu_.set_carry((value & 1) != 0);
    } else {
      return false;
    }
    return true;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(cycles_); }

  [[nodiscard]] std::string cpu_name() const override { return "MELPS 4"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    return {text(static_cast<std::uint32_t>(address & 0x7FF)), 1};
  }
  [[nodiscard]] std::string trace_header() const override { return "MELPS 4 PC, instruction; A B DP (Z, X, Y) C CY"; }

private:
  [[nodiscard]] std::string text(std::uint32_t at) const {
    const auto address = static_cast<std::uint16_t>(at);
    return devices::disassemble_melps4(address, cpu_.peek_rom(address));
  }
  [[nodiscard]] std::uint32_t stack_pointer() const override { return 0; }
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override { return hex(pc, 3) + "  " + text(pc); }
  [[nodiscard]] std::string trace_registers() const override {
    return "A=" + hex(cpu_.a(), 1) + " B=" + hex(cpu_.b(), 1) + " DP=" + hex(cpu_.data_pointer(), 2) +
           " C=" + hex(cpu_.carry() ? 1 : 0, 1);
  }

  Cpu& cpu_;
  const std::int64_t& cycles_;
};

} // namespace vitrine::cores
