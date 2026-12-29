// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cpu_debug.h"
#include "devices/cpu/tlcs900h/tlcs900h.h"
#include "devices/cpu/tlcs900h/tlcs900h_disassembler.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// The debugger's services over a machine's TLCS-900/H. `clock` is the machine's.
template <class Cpu>
class Tlcs900Debug final : public CpuDebug {
public:
  using Peek = std::function<std::uint8_t(std::uint32_t)>;

  Tlcs900Debug(Cpu& cpu, const std::int64_t& clock, Peek peek) : cpu_(cpu), clock_(clock), peek_(std::move(peek)) {}

  // ---- emu::Debuggable ----
  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    std::vector<emu::RegisterValue> values;
    for (std::size_t index = 0; index < kNames.size(); ++index) {
      values.push_back({kNames[index], cpu_.reg(code_of(index)), 32});
    }
    values.push_back({"PC", cpu_.pc(), 24});
    values.push_back({"SR", cpu_.sr(), 16});
    return values;
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto word = static_cast<std::uint32_t>(value & 0xFFFFFFFF);
    if (name == "PC") {
      cpu_.set_pc(word & 0xFFFFFF);
      return true;
    }
    if (name == "SR") {
      cpu_.set_sr(static_cast<std::uint16_t>(word & 0xFFFF));
      return true;
    }
    for (std::size_t index = 0; index < kNames.size(); ++index) {
      if (name == kNames[index]) {
        cpu_.set_reg(code_of(index), word);
        return true;
      }
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(clock_); }

  // ---- emu::Disassembler ----
  [[nodiscard]] std::string cpu_name() const override { return "TLCS-900/H"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    const auto text = devices::tlcs900_disassemble(static_cast<std::uint32_t>(address & 0xFFFFFF),
                                                   code_at(static_cast<std::uint32_t>(address & 0xFFFFFF)));
    return {text.text, text.length};
  }

  [[nodiscard]] std::string trace_header() const override { return "PC, opcodes, instruction; the registers"; }

private:
  using Code = std::array<std::uint8_t, devices::kTlcs900Longest>;
  static constexpr std::array<const char*, 8> kNames = {"XWA", "XBC", "XDE", "XHL", "XIX", "XIY", "XIZ", "XSP"};

  [[nodiscard]] static unsigned code_of(std::size_t index) { return 0xE0 + static_cast<unsigned>(index) * 4; }
  [[nodiscard]] Code code_at(std::uint32_t address) const {
    Code code{};
    for (std::size_t index = 0; index < code.size(); ++index) {
      code[index] = peek_((address + static_cast<std::uint32_t>(index)) & 0xFFFFFF);
    }
    return code;
  }
  [[nodiscard]] std::uint32_t stack_pointer() const override { return cpu_.reg(code_of(7)); }
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override {
    const Code code = code_at(pc);
    const auto text = devices::tlcs900_disassemble(pc, code);
    std::string line = hex(pc, 6) + "  ";
    for (std::size_t index = 0; index < code.size(); ++index) {
      line += static_cast<int>(index) < text.length ? hex(code[index], 2) + " " : "   ";
    }
    return line + " " + text.text;
  }
  [[nodiscard]] std::string trace_registers() const override {
    std::string line;
    for (std::size_t index = 0; index < kNames.size(); ++index) {
      line += std::string(kNames[index]) + "=" + hex(cpu_.reg(code_of(index)), 8) + " ";
    }
    return line + "SR=" + hex(cpu_.sr(), 4);
  }

  Cpu& cpu_;
  const std::int64_t& clock_;
  Peek peek_;
};

} // namespace vitrine::cores
