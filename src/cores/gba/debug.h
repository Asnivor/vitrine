// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "core.hh"
#include "cores/shared/cpu_debug.h"
#include "devices/cpu/arm/thumb.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores::gba {

// The debugger's services over the console's ARM7TDMI.
class Debug final : public CpuDebug {
public:
  using Peek = std::function<std::uint8_t(std::uint32_t)>;

  Debug(nba::core::Core& machine, const std::int64_t& clocks, Peek peek)
      : machine_(machine), clocks_(clocks), peek_(std::move(peek)) {}

  // Of the instruction that runs next; the pipeline is two ahead of it.
  [[nodiscard]] std::uint32_t pc() const {
    const auto& state = machine_.cpu.state;
    return state.cpsr.f.thumb != 0 ? (state.r15 & ~1U) - 4 : (state.r15 & ~3U) - 8;
  }

  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    std::vector<emu::RegisterValue> values;
    for (unsigned index = 0; index < kPc; ++index) {
      values.push_back({"R" + std::to_string(index), machine_.cpu.state.reg[index], 32});
    }
    values.push_back({"PC", pc(), 32});
    values.push_back({"CPSR", machine_.cpu.state.cpsr.v, 32});
    return values;
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    for (unsigned index = 0; index < kPc; ++index) {
      if (name == "R" + std::to_string(index)) {
        machine_.cpu.state.reg[index] = static_cast<std::uint32_t>(value & 0xFFFFFFFF);
        return true;
      }
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(clocks_); }

  [[nodiscard]] std::string cpu_name() const override { return "ARM7TDMI"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  // In the state that the processor is in now.
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    const auto at = static_cast<std::uint32_t>(address & 0xFFFFFFFF);
    if (machine_.cpu.state.cpsr.f.thumb == 0) {
      return {devices::arm7tdmi_disassemble(at & ~3U, half(at & ~3U) | half((at & ~3U) + 2) << 16), 4};
    }
    std::string text = devices::thumb_disassemble(at & ~1U, static_cast<std::uint16_t>(half(at & ~1U)),
                                                  static_cast<std::uint16_t>(half((at & ~1U) + 2)));
    return {std::move(text), 2};
  }
  [[nodiscard]] std::string trace_header() const override { return "PC, opcode, instruction; the registers, CY"; }

private:
  static constexpr unsigned kPc = 15;

  [[nodiscard]] std::uint32_t half(std::uint32_t address) const {
    return peek_(address) | static_cast<std::uint32_t>(peek_(address + 1)) << 8;
  }
  [[nodiscard]] std::uint32_t stack_pointer() const override { return machine_.cpu.state.r13; }
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override {
    const bool thumb = machine_.cpu.state.cpsr.f.thumb != 0;
    const std::string opcode = thumb ? hex(half(pc), 4) + "    " : hex(half(pc) | half(pc + 2) << 16, 8);
    return hex(pc, 8) + "  " + opcode + "  " + disassemble(pc).text;
  }
  [[nodiscard]] std::string trace_registers() const override {
    std::string line;
    for (unsigned index = 0; index < kPc; ++index) {
      line += "R" + std::to_string(index) + "=" + hex(machine_.cpu.state.reg[index], 8) + " ";
    }
    return line + "CPSR=" + hex(machine_.cpu.state.cpsr.v, 8);
  }

  nba::core::Core& machine_;
  const std::int64_t& clocks_;
  Peek peek_;
};

} // namespace vitrine::cores::gba
