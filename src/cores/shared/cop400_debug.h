// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cpu_debug.h"
#include "devices/cpu/cop400/cop400_disassembler.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {

// The debugger's services over a processor of the COP400 family.
template <class Cpu>
class Cop400Debug final : public CpuDebug {
public:
  Cop400Debug(Cpu& cpu, const std::int64_t& cycles) : cpu_(cpu), cycles_(cycles) {}

  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    return {{"PC", cpu_.pc(), 11}, {"A", cpu_.a(), 4}, {"B", cpu_.b(), 7}, {"C", cpu_.carry() ? 1u : 0u, 1}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    if (name == "PC") {
      cpu_.set_pc(static_cast<std::uint16_t>(value & 0x7FF));
    } else if (name == "A") {
      cpu_.set_a(static_cast<std::uint8_t>(value & 0xF));
    } else if (name == "B") {
      cpu_.set_b(static_cast<std::uint8_t>(value & 0x7F));
    } else if (name == "C") {
      cpu_.set_carry((value & 1) != 0);
    } else {
      return false;
    }
    return true;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(cycles_); }

  [[nodiscard]] std::string cpu_name() const override { return "COP400"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    const auto instruction = decoded(static_cast<std::uint32_t>(address));
    return {instruction.text, instruction.length};
  }
  [[nodiscard]] std::string trace_header() const override { return "COP400 PC, instruction; A B C CY"; }

private:
  [[nodiscard]] devices::Cop400Instruction decoded(std::uint32_t address) const {
    const auto rom = cpu_.rom();
    return devices::disassemble_cop420(rom, static_cast<std::uint16_t>(address & (rom.size() - 1)));
  }
  [[nodiscard]] std::uint32_t stack_pointer() const override { return 0; }
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override {
    return hex(pc, 3) + "  " + decoded(pc).text;
  }
  [[nodiscard]] std::string trace_registers() const override {
    return "A=" + hex(cpu_.a(), 1) + " B=" + hex(cpu_.b(), 2) + " C=" + hex(cpu_.carry() ? 1 : 0, 1);
  }

  Cpu& cpu_;
  const std::int64_t& cycles_;
};

} // namespace vitrine::cores
