// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cpu_debug.h"
#include "devices/cpu/lh5801/lh5801_disassembler.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// The debugger services over a Sharp LH5801.
template <class Cpu>
class Lh5801Debug final : public CpuDebug {
public:
  using Peek = std::function<std::uint8_t(std::uint16_t)>;

  Lh5801Debug(Cpu& cpu, Peek peek) : cpu_(cpu), peek_(std::move(peek)) {}

  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    return {{"P", cpu_.pc(), 16}, {"S", cpu_.sp(), 16}, {"X", cpu_.x(), 16}, {"Y", cpu_.y(), 16},
            {"U", cpu_.u(), 16},  {"A", cpu_.a(), 8},   {"T", cpu_.t(), 8}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto byte = static_cast<std::uint8_t>(value & 0xFF);
    const auto word = static_cast<std::uint16_t>(value & 0xFFFF);
    if (name == "P") {
      cpu_.set_pc(word);
    } else if (name == "S") {
      cpu_.set_sp(word);
    } else if (name == "X") {
      cpu_.set_x(word);
    } else if (name == "Y") {
      cpu_.set_y(word);
    } else if (name == "U") {
      cpu_.set_u(word);
    } else if (name == "A") {
      cpu_.set_a(byte);
    } else if (name == "T") {
      cpu_.set_t(byte);
    } else {
      return false;
    }
    return true;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return cpu_.total_cycles(); }
  [[nodiscard]] std::string cpu_name() const override { return "LH5801"; }
  [[nodiscard]] std::string pc_register() const override { return "P"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    auto instruction = devices::disassemble_lh5801(static_cast<std::uint16_t>(address), peek_);
    return {std::move(instruction.text), instruction.length};
  }
  [[nodiscard]] std::string trace_header() const override { return "LH5801 P, instruction; S X Y U A T CY"; }

private:
  [[nodiscard]] std::uint32_t stack_pointer() const override { return cpu_.sp(); }
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override {
    auto instruction = devices::disassemble_lh5801(static_cast<std::uint16_t>(pc), peek_);
    return hex(pc, 4) + "  " + instruction.text;
  }
  [[nodiscard]] std::string trace_registers() const override {
    return "S=" + hex(cpu_.sp(), 4) + " X=" + hex(cpu_.x(), 4) + " Y=" + hex(cpu_.y(), 4) + " U=" + hex(cpu_.u(), 4) +
           " A=" + hex(cpu_.a(), 2) + " T=" + hex(cpu_.t(), 2);
  }

  Cpu& cpu_;
  Peek peek_;
};

} // namespace vitrine::cores
