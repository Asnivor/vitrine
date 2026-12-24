// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cpu_debug.h"
#include "devices/cpu/m6809/m6809_disassembler.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// The debugger's services over a machine's one 6809, whose cycles the machine counts.
template <class Cpu>
class M6809Debug final : public CpuDebug {
public:
  using Peek = std::function<std::uint8_t(std::uint16_t)>;

  M6809Debug(Cpu& cpu, const std::int64_t& cycles, Peek peek) : cpu_(cpu), cycles_(cycles), peek_(std::move(peek)) {}

  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    return {{"A", cpu_.A, 8},  {"B", cpu_.B, 8},  {"X", cpu_.X, 16},   {"Y", cpu_.Y, 16}, {"U", cpu_.U, 16},
            {"S", cpu_.S, 16}, {"DP", cpu_.DP, 8}, {"PC", cpu_.PC, 16}, {"CC", cpu_.CC, 8}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto word = static_cast<std::uint16_t>(value & 0xFFFF);
    const auto byte = static_cast<std::uint8_t>(value & 0xFF);
    if (name == "A") {
      cpu_.A = byte;
    } else if (name == "B") {
      cpu_.B = byte;
    } else if (name == "X") {
      cpu_.X = word;
    } else if (name == "Y") {
      cpu_.Y = word;
    } else if (name == "U") {
      cpu_.U = word;
    } else if (name == "S") {
      cpu_.S = word;
    } else if (name == "DP") {
      cpu_.DP = byte;
    } else if (name == "PC") {
      cpu_.PC = word;
    } else if (name == "CC") {
      cpu_.CC = byte;
    } else {
      return false;
    }
    return true;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(cycles_); }

  [[nodiscard]] std::string cpu_name() const override { return "6809"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    auto instruction = devices::disassemble_m6809(static_cast<std::uint16_t>(address), peek_);
    return {std::move(instruction.text), instruction.length};
  }
  [[nodiscard]] std::string trace_header() const override { return "6809 PC, instruction; A B X Y U S DP CC CY"; }

private:
  [[nodiscard]] std::uint32_t stack_pointer() const override { return cpu_.S; }
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override {
    return hex(pc, 4) + "  " + devices::disassemble_m6809(static_cast<std::uint16_t>(pc), peek_).text;
  }
  [[nodiscard]] std::string trace_registers() const override {
    return "A=" + hex(cpu_.A, 2) + " B=" + hex(cpu_.B, 2) + " X=" + hex(cpu_.X, 4) + " Y=" + hex(cpu_.Y, 4) +
           " U=" + hex(cpu_.U, 4) + " S=" + hex(cpu_.S, 4) + " DP=" + hex(cpu_.DP, 2) + " CC=" + hex(cpu_.CC, 2);
  }

  Cpu& cpu_;
  const std::int64_t& cycles_;
  Peek peek_;
};

} // namespace vitrine::cores
