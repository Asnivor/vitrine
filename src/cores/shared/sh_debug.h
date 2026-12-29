// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cpu_debug.h"
#include "devices/cpu/sh2/sh_disassembler.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// The debugger's services over a machine's SH-1 or SH-2. `clock` is the machine's, in the processor's clocks.
template <class Cpu>
class ShDebug final : public CpuDebug {
public:
  using PeekWord = std::function<std::uint32_t(std::uint32_t)>;

  ShDebug(Cpu& cpu, const std::int64_t& clock, PeekWord peek, std::string name, bool second)
      : cpu_(cpu), clock_(clock), peek_(std::move(peek)), name_(std::move(name)), second_(second) {}

  // ---- emu::Debuggable ----
  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    std::vector<emu::RegisterValue> values;
    for (std::size_t index = 0; index < kRegisters; ++index) {
      values.push_back({"R" + std::to_string(index), cpu_.reg(index), 32});
    }
    values.push_back({"PC", cpu_.next(), 32});
    values.push_back({"SR", cpu_.status(), 32});
    values.push_back({"PR", cpu_.procedure(), 32});
    values.push_back({"GBR", cpu_.global_base(), 32});
    values.push_back({"VBR", cpu_.vector_base(), 32});
    values.push_back({"MACH", cpu_.sum_high(), 32});
    values.push_back({"MACL", cpu_.sum_low(), 32});
    return values;
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto word = static_cast<std::uint32_t>(value & 0xFFFFFFFF);
    if (name == "PC") {
      cpu_.go_to(word & ~1U);
      return true;
    }
    if (name == "SR") {
      cpu_.set_status(word);
      return true;
    }
    for (std::size_t index = 0; index < kRegisters; ++index) {
      if (name == "R" + std::to_string(index)) {
        cpu_.set_reg(index, word);
        return true;
      }
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(clock_); }

  // ---- emu::Disassembler ----
  [[nodiscard]] std::string cpu_name() const override { return name_; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    const auto even = static_cast<std::uint32_t>(address & 0xFFFFFFFE);
    return {devices::sh_disassemble(even, peek_(even), second_), 2};
  }

  [[nodiscard]] std::string trace_header() const override { return "PC, opcode, instruction; the registers, SR"; }

private:
  static constexpr std::size_t kRegisters = 16;

  [[nodiscard]] std::uint32_t stack_pointer() const override { return cpu_.reg(kRegisters - 1); }
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override {
    const std::uint32_t code = peek_(pc);
    return hex(pc, 8) + "  " + hex(code, 4) + "  " + devices::sh_disassemble(pc, code, second_);
  }
  [[nodiscard]] std::string trace_registers() const override {
    std::string line;
    for (std::size_t index = 0; index < kRegisters; ++index) {
      line += "R" + std::to_string(index) + "=" + hex(cpu_.reg(index), 8) + " ";
    }
    return line + "SR=" + hex(cpu_.status(), 3);
  }

  Cpu& cpu_;
  const std::int64_t& clock_;
  PeekWord peek_;
  std::string name_;
  bool second_;
};

} // namespace vitrine::cores
