// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cpu_debug.h"
#include "devices/cpu/s2650/s2650_disassembler.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// The debugger's services over a machine's one 2650, whose cycles the machine counts. R1 to R3 are the set in use.
template <class Cpu>
class S2650Debug final : public CpuDebug {
public:
  using Peek = std::function<std::uint8_t(std::uint16_t)>;

  S2650Debug(Cpu& cpu, const std::int64_t& cycles, Peek peek) : cpu_(cpu), cycles_(cycles), peek_(std::move(peek)) {}

  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    return {{"PC", cpu_.PC, 16},  {"R0", cpu_.R[0], 8}, {"R1", cpu_.R[1], 8},  {"R2", cpu_.R[2], 8},
            {"R3", cpu_.R[3], 8}, {"PSL", cpu_.PSL, 8}, {"PSU", cpu_.psu(), 8}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto byte = static_cast<std::uint8_t>(value & 0xFF);
    if (name == "PC") {
      cpu_.PC = static_cast<std::uint16_t>(value & 0x7FFF);
    } else if (name == "PSL") {
      cpu_.set_psl(byte);
    } else if (name == "PSU") {
      cpu_.set_psu(byte);
    } else if (name.size() == 2 && name[0] == 'R' && name[1] >= '0' && name[1] <= '3') {
      cpu_.R[static_cast<std::size_t>(name[1] - '0')] = byte;
    } else {
      return false;
    }
    return true;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(cycles_); }

  [[nodiscard]] std::string cpu_name() const override { return "2650"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    auto instruction = devices::disassemble_s2650(static_cast<std::uint16_t>(address), peek_);
    return {std::move(instruction.text), instruction.length};
  }
  [[nodiscard]] std::string trace_header() const override { return "2650 PC, instruction; R0 R1 R2 R3 PSU PSL CY"; }

private:
  // The stack is inside the chip: its depth, in the PSU.
  [[nodiscard]] std::uint32_t stack_pointer() const override { return cpu_.psu() & Cpu::kStackPointer; }
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override {
    return hex(pc, 4) + "  " + devices::disassemble_s2650(static_cast<std::uint16_t>(pc), peek_).text;
  }
  [[nodiscard]] std::string trace_registers() const override {
    return "R0=" + hex(cpu_.R[0], 2) + " R1=" + hex(cpu_.R[1], 2) + " R2=" + hex(cpu_.R[2], 2) +
           " R3=" + hex(cpu_.R[3], 2) + " PSU=" + hex(cpu_.psu(), 2) + " PSL=" + hex(cpu_.PSL, 2);
  }

  Cpu& cpu_;
  const std::int64_t& cycles_;
  Peek peek_;
};

} // namespace vitrine::cores
