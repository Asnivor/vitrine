// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cpu_debug.h"
#include "devices/cpu/arm/arm7tdmi.h"
#include "devices/cpu/arm/thumb.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// The debugger's services over a machine's one ARM7TDMI. What it disassembles is Thumb or not as the processor is now.
template <class Cpu>
class Arm7Debug final : public CpuDebug {
public:
  // A halfword or a word as the program sees it, without any effect.
  using Peek = std::function<std::uint32_t(std::uint32_t address, unsigned bytes)>;

  Arm7Debug(Cpu& cpu, const std::int64_t& clock, Peek peek) : cpu_(cpu), clock_(clock), peek_(std::move(peek)) {}

  // ---- emu::Debuggable ----
  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    std::vector<emu::RegisterValue> values;
    for (unsigned index = 0; index < kPc; ++index) {
      values.push_back({"R" + std::to_string(index), cpu_.reg(index), 32});
    }
    values.push_back({"PC", cpu_.pc(), 32});
    values.push_back({"CPSR", cpu_.cpsr(), 32});
    values.push_back({"SPSR", cpu_.spsr(), 32});
    return values;
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto word = static_cast<std::uint32_t>(value & 0xFFFFFFFF);
    if (name == "CPSR") {
      cpu_.set_cpsr(word);
      return true;
    }
    for (unsigned index = 0; index <= kPc; ++index) {
      if (name == (index == kPc ? "PC" : "R" + std::to_string(index))) {
        cpu_.set_register(index, word);
        return true;
      }
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(clock_); }

  // ---- emu::Disassembler ----
  [[nodiscard]] std::string cpu_name() const override { return "ARM7TDMI"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    const auto at = static_cast<std::uint32_t>(address & (cpu_.thumb() ? 0xFFFFFFFE : 0xFFFFFFFC));
    if (!cpu_.thumb()) {
      return {text(at), 4};
    }
    const bool long_branch = (peek_(at, 2) & 0xF800) == 0xF000;
    return {text(at), long_branch ? 4 : 2};
  }

  [[nodiscard]] std::string trace_header() const override { return "PC, opcode, instruction; the registers, CY"; }

private:
  static constexpr unsigned kPc = 15;

  [[nodiscard]] std::string text(std::uint32_t at) const {
    if (!cpu_.thumb()) {
      return devices::arm7tdmi_disassemble(at, peek_(at, 4));
    }
    return devices::thumb_disassemble(at, static_cast<std::uint16_t>(peek_(at, 2)),
                                      static_cast<std::uint16_t>(peek_(at + 2, 2)));
  }
  [[nodiscard]] std::uint32_t stack_pointer() const override { return cpu_.reg(13); }
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override {
    const unsigned bytes = cpu_.thumb() ? 2 : 4;
    return hex(pc, 8) + "  " + hex(peek_(pc, bytes), static_cast<int>(bytes) * 2) + "  " + text(pc);
  }
  [[nodiscard]] std::string trace_registers() const override {
    std::string line;
    for (unsigned index = 0; index < kPc; ++index) {
      line += "R" + std::to_string(index) + "=" + hex(cpu_.reg(index), 8) + " ";
    }
    return line + "CPSR=" + hex(cpu_.cpsr(), 8);
  }

  Cpu& cpu_;
  const std::int64_t& clock_;
  Peek peek_;
};

} // namespace vitrine::cores
