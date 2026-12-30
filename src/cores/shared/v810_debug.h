// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cpu_debug.h"
#include "devices/cpu/v810/v810.h"
#include "devices/cpu/v810/v810_disassembler.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// The debugger's services over a machine's V810. `clock` is the machine's, in the processor's clocks.
template <class Cpu>
class V810Debug final : public CpuDebug {
public:
  using PeekHalfword = std::function<std::uint32_t(std::uint32_t)>;

  V810Debug(Cpu& cpu, const std::int64_t& clock, PeekHalfword peek, std::string name, bool nvc)
      : cpu_(cpu), clock_(clock), peek_(std::move(peek)), name_(std::move(name)), nvc_(nvc) {}

  // ---- emu::Debuggable ----
  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    std::vector<emu::RegisterValue> values;
    for (unsigned index = 1; index < kRegisters; ++index) {
      values.push_back({"R" + std::to_string(index), cpu_.reg(index), 32});
    }
    values.push_back({"PC", cpu_.pc(), 32});
    values.push_back({"PSW", cpu_.psw(), 32});
    for (const auto& [name, index] : kSystem) {
      values.push_back({name, cpu_.system_register(index), 32});
    }
    return values;
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto word = static_cast<std::uint32_t>(value & 0xFFFFFFFF);
    if (name == "PC") {
      cpu_.set_pc(word);
      return true;
    }
    if (name == "PSW") {
      cpu_.set_psw(word);
      return true;
    }
    for (unsigned index = 1; index < kRegisters; ++index) {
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
    const auto text = read(static_cast<std::uint32_t>(address & 0xFFFFFFFE));
    return {text.text, text.length};
  }

  [[nodiscard]] std::string trace_header() const override { return "PC, opcode, instruction; the registers, CY"; }

private:
  struct System {
    const char* name;
    unsigned index;
  };
  static constexpr unsigned kRegisters = 32;
  static constexpr std::array<System, 5> kSystem = {{{"EIPC", 0}, {"EIPSW", 1}, {"FEPC", 2}, {"FEPSW", 3}, {"ECR", 4}}};

  [[nodiscard]] devices::V810Disassembly read(std::uint32_t address) const {
    return devices::v810_disassemble(address, peek_(address), peek_(address + 2), nvc_);
  }
  [[nodiscard]] std::uint32_t stack_pointer() const override { return cpu_.reg(3); }
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override {
    const auto text = read(pc);
    return hex(pc, 8) + "  " + hex(peek_(pc), 4) + " " + (text.length == 4 ? hex(peek_(pc + 2), 4) : "    ") + "  " +
           text.text;
  }
  [[nodiscard]] std::string trace_registers() const override {
    std::string line;
    for (unsigned index = 1; index < kRegisters; ++index) {
      line += "R" + std::to_string(index) + "=" + hex(cpu_.reg(index), 8) + " ";
    }
    return line + "PSW=" + hex(cpu_.psw(), 8);
  }

  Cpu& cpu_;
  const std::int64_t& clock_;
  PeekHalfword peek_;
  std::string name_;
  bool nvc_;
};

} // namespace vitrine::cores
