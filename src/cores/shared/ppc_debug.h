// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cpu_debug.h"
#include "devices/cpu/ppc603/ppc_disassembler.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// The debugger's services over a machine's PowerPC. Addresses are the program's own, as its page table has them now.
template <class Cpu>
class PpcDebug final : public CpuDebug {
public:
  PpcDebug(Cpu& cpu, std::string name) : cpu_(cpu), name_(std::move(name)) {}

  // The CPU up to a time, and with somebody watching an instruction at a time.
  void run(std::uint64_t until) {
    if (!watching()) {
      cpu_.run(until);
      return;
    }
    while (cpu_.clocks() < until) {
      const std::uint32_t pc = cpu_.pc();
      const std::uint32_t vector = pc & kVectorBits;
      instruction(pc, vector == kInterruptVector || vector == kDecrementerVector);
      cpu_.run(cpu_.clocks() + 1);
    }
  }

  // ---- emu::Debuggable ----
  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    std::vector<emu::RegisterValue> values;
    for (std::size_t index = 0; index < kRegisters; ++index) {
      values.push_back({"R" + std::to_string(index), cpu_.gpr(static_cast<int>(index)), 32});
    }
    values.push_back({"PC", cpu_.pc(), 32});
    values.push_back({"LR", cpu_.lr(), 32});
    values.push_back({"CTR", cpu_.ctr(), 32});
    values.push_back({"CR", cpu_.cr(), 32});
    values.push_back({"XER", cpu_.xer(), 32});
    values.push_back({"MSR", cpu_.msr(), 32});
    values.push_back({"SRR0", cpu_.srr0(), 32});
    values.push_back({"SRR1", cpu_.srr1(), 32});
    return values;
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    for (std::size_t index = 0; index < kRegisters; ++index) {
      if (name == "R" + std::to_string(index)) {
        cpu_.set_gpr(static_cast<int>(index), static_cast<std::uint32_t>(value & 0xFFFFFFFF));
        return true;
      }
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return cpu_.clocks(); }

  // ---- emu::Disassembler ----
  [[nodiscard]] std::string cpu_name() const override { return name_; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    const auto at = static_cast<std::uint32_t>(address & 0xFFFFFFFC);
    std::uint32_t word = 0;
    return {cpu_.peek(at, true, word) ? devices::ppc_disassemble(at, word) : "?", 4};
  }

  [[nodiscard]] std::string trace_header() const override { return "PC, opcode, instruction; the registers"; }

private:
  static constexpr std::size_t kRegisters = 32;
  static constexpr std::uint32_t kVectorBits =
      0x000FFFFF; // the vectors are at the bottom of memory or in its last megabyte
  static constexpr std::uint32_t kInterruptVector = 0x500;
  static constexpr std::uint32_t kDecrementerVector = 0x900;

  [[nodiscard]] std::uint32_t stack_pointer() const override { return cpu_.gpr(1); }
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override {
    std::uint32_t word = 0;
    if (!cpu_.peek(pc, true, word)) {
      return hex(pc, 8) + "  not mapped";
    }
    return hex(pc, 8) + "  " + hex(word, 8) + "  " + devices::ppc_disassemble(pc, word);
  }
  [[nodiscard]] std::string trace_registers() const override {
    std::string line;
    for (std::size_t index = 0; index < kRegisters; ++index) {
      line += "R" + std::to_string(index) + "=" + hex(cpu_.gpr(static_cast<int>(index)), 8) + " ";
    }
    return line + "LR=" + hex(cpu_.lr(), 8) + " CTR=" + hex(cpu_.ctr(), 8) + " CR=" + hex(cpu_.cr(), 8);
  }

  Cpu& cpu_;
  std::string name_;
};

} // namespace vitrine::cores
