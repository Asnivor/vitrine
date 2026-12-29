// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cpu_debug.h"
#include "devices/cpu/h8300/h8300.h"
#include "devices/cpu/h8300/h8300_disassembler.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// The debugger's services over a machine's H8/300. `clock` is the machine's.
template <class Cpu>
class H8300Debug final : public CpuDebug {
public:
  using Peek = std::function<std::uint8_t(std::uint16_t)>;

  H8300Debug(Cpu& cpu, const std::int64_t& clock, Peek peek) : cpu_(cpu), clock_(clock), peek_(std::move(peek)) {}

  // ---- emu::Debuggable ----
  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    std::vector<emu::RegisterValue> values;
    for (std::size_t index = 0; index < kNames.size(); ++index) {
      values.push_back({kNames[index], cpu_.reg(index), 16});
    }
    values.push_back({"PC", cpu_.pc(), 16});
    values.push_back({"CCR", cpu_.ccr(), 8});
    return values;
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto word = static_cast<std::uint16_t>(value & 0xFFFF);
    if (name == "PC") {
      cpu_.set_pc(word);
      return true;
    }
    if (name == "CCR") {
      cpu_.set_ccr(static_cast<std::uint8_t>(value & 0xFF));
      return true;
    }
    for (std::size_t index = 0; index < kNames.size(); ++index) {
      if (name == kNames[index]) {
        cpu_.set_reg(index, word);
        return true;
      }
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(clock_); }

  // ---- emu::Disassembler ----
  [[nodiscard]] std::string cpu_name() const override { return "H8/300"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    const auto at = static_cast<std::uint16_t>(address & 0xFFFE);
    const auto text = devices::h8300_disassemble(at, code_at(at));
    return {text.text, text.length};
  }

  [[nodiscard]] std::string trace_header() const override { return "PC, opcodes, instruction; the registers"; }

private:
  using Code = std::array<std::uint8_t, devices::kH8300Longest>;
  static constexpr std::array<const char*, 8> kNames = {"R0", "R1", "R2", "R3", "R4", "R5", "R6", "R7"};

  [[nodiscard]] Code code_at(std::uint16_t address) const {
    Code code{};
    for (std::size_t index = 0; index < code.size(); ++index) {
      code[index] = peek_(static_cast<std::uint16_t>((address + index) & 0xFFFF));
    }
    return code;
  }
  [[nodiscard]] std::uint32_t stack_pointer() const override { return cpu_.reg(7); }
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override {
    const auto at = static_cast<std::uint16_t>(pc & 0xFFFF);
    const Code code = code_at(at);
    const auto text = devices::h8300_disassemble(at, code);
    std::string line = hex(pc, 4) + "  ";
    for (std::size_t index = 0; index < code.size(); ++index) {
      line += static_cast<int>(index) < text.length ? hex(code[index], 2) + " " : "   ";
    }
    return line + " " + text.text;
  }
  [[nodiscard]] std::string trace_registers() const override {
    std::string line;
    for (std::size_t index = 0; index < kNames.size(); ++index) {
      line += std::string(kNames[index]) + "=" + hex(cpu_.reg(index), 4) + " ";
    }
    return line + "CCR=" + hex(cpu_.ccr(), 2);
  }

  Cpu& cpu_;
  const std::int64_t& clock_;
  Peek peek_;
};

} // namespace vitrine::cores
