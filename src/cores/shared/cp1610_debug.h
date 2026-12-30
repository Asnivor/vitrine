// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cpu_debug.h"
#include "devices/cpu/cp1610/cp1610.h"
#include "devices/cpu/cp1610/cp1610_disassembler.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// The debugger's services over a machine's one CP1610, whose cycles the machine counts. Addresses are of words.
template <class Cpu>
class Cp1610Debug final : public CpuDebug {
public:
  using Peek = std::function<std::uint16_t(std::uint16_t)>;

  Cp1610Debug(Cpu& cpu, const std::int64_t& cycles, Peek peek) : cpu_(cpu), cycles_(cycles), peek_(std::move(peek)) {}

  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    std::vector<emu::RegisterValue> out = {{"PC", cpu_.R[Cpu::kPc], 16}, {"SP", cpu_.R[Cpu::kSp], 16}};
    for (std::size_t index = 0; index < Cpu::kSp; ++index) {
      out.push_back({"R" + std::to_string(index), cpu_.R[index], 16});
    }
    out.push_back({"SW", cpu_.status(), 8});
    return out;
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto word = static_cast<std::uint16_t>(value & 0xFFFF);
    if (name == "PC") {
      cpu_.R[Cpu::kPc] = word;
    } else if (name == "SP") {
      cpu_.R[Cpu::kSp] = word;
    } else if (name == "SW") {
      cpu_.set_status(static_cast<std::uint8_t>(value & 0xFF));
    } else if (name.size() == 2 && name[0] == 'R' && name[1] >= '0' && name[1] <= '7') {
      cpu_.R[static_cast<std::size_t>(name[1] - '0')] = word;
    } else {
      return false;
    }
    return true;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(cycles_); }

  [[nodiscard]] std::string cpu_name() const override { return "CP1610"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    return devices::disassemble_cp1610(static_cast<std::uint16_t>(address), peek_);
  }
  [[nodiscard]] std::string trace_header() const override { return "CP1610 PC, instruction; R0 to R6 SW CY"; }

private:
  // The stack counts up, and the debugger expects one that counts down.
  [[nodiscard]] std::uint32_t stack_pointer() const override { return 0xFFFFu - cpu_.R[Cpu::kSp]; }
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override {
    return hex(pc, 4) + "  " + devices::disassemble_cp1610(static_cast<std::uint16_t>(pc), peek_).text;
  }
  [[nodiscard]] std::string trace_registers() const override {
    std::string out;
    for (std::size_t index = 0; index <= Cpu::kSp; ++index) {
      out += "R" + std::to_string(index) + "=" + hex(cpu_.R[index], 4) + " ";
    }
    return out + "SW=" + hex(cpu_.status(), 2);
  }

  Cpu& cpu_;
  const std::int64_t& cycles_;
  Peek peek_;
};

} // namespace vitrine::cores
