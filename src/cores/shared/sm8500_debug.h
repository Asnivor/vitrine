// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cpu_debug.h"
#include "devices/cpu/sm8500/sm8500.h"
#include "devices/cpu/sm8500/sm8500_disassembler.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// The debugger's services over a machine's SM85CPU. `clock` is the machine's.
template <class Cpu>
class Sm8500Debug final : public CpuDebug {
public:
  using Peek = std::function<std::uint8_t(std::uint16_t)>;

  Sm8500Debug(Cpu& cpu, const std::int64_t& clock, Peek peek) : cpu_(cpu), clock_(clock), peek_(std::move(peek)) {}

  // ---- emu::Debuggable ----
  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    std::vector<emu::RegisterValue> values;
    for (std::size_t index = 0; index < kNames.size(); ++index) {
      values.push_back({kNames[index], pair(index), 16});
    }
    values.push_back({"PC", cpu_.pc(), 16});
    values.push_back({"SP", cpu_.sp(), 16});
    values.push_back({"PS0", cpu_.ps0(), 8});
    values.push_back({"PS1", cpu_.ps1(), 8});
    return values;
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto word = static_cast<std::uint16_t>(value & 0xFFFF);
    const auto byte = static_cast<std::uint8_t>(value & 0xFF);
    if (name == "PC") {
      cpu_.set_pc(word);
    } else if (name == "SP") {
      cpu_.set_sp(word);
    } else if (name == "PS0") {
      cpu_.set_ps0(byte);
    } else if (name == "PS1") {
      cpu_.set_ps1(byte);
    } else {
      for (std::size_t index = 0; index < kNames.size(); ++index) {
        if (name == kNames[index]) {
          cpu_.set_file(static_cast<std::uint8_t>(index * 2), static_cast<std::uint8_t>(word >> 8));
          cpu_.set_file(static_cast<std::uint8_t>(index * 2 + 1), byte);
          return true;
        }
      }
      return false;
    }
    return true;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(clock_); }

  // ---- emu::Disassembler ----
  [[nodiscard]] std::string cpu_name() const override { return "SM8500"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    const auto at = static_cast<std::uint16_t>(address & 0xFFFF);
    const auto text = devices::sm8500_disassemble(at, code_at(at));
    return {text.text, text.length};
  }

  [[nodiscard]] std::string trace_header() const override { return "PC, opcodes, instruction; the registers"; }

private:
  using Code = std::array<std::uint8_t, devices::kSm8500Longest>;
  static constexpr std::array<const char*, 8> kNames = {"RR0", "RR2", "RR4", "RR6", "RR8", "RR10", "RR12", "RR14"};

  [[nodiscard]] std::uint16_t pair(std::size_t index) const {
    return static_cast<std::uint16_t>(cpu_.file(static_cast<std::uint8_t>(index * 2)) << 8 |
                                      cpu_.file(static_cast<std::uint8_t>(index * 2 + 1)));
  }
  [[nodiscard]] Code code_at(std::uint16_t address) const {
    Code code{};
    for (std::size_t index = 0; index < code.size(); ++index) {
      code[index] = peek_(static_cast<std::uint16_t>((address + index) & 0xFFFF));
    }
    return code;
  }
  [[nodiscard]] std::uint32_t stack_pointer() const override { return cpu_.sp(); }
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override {
    const auto at = static_cast<std::uint16_t>(pc & 0xFFFF);
    const Code code = code_at(at);
    const auto text = devices::sm8500_disassemble(at, code);
    std::string line = hex(pc, 4) + "  ";
    for (std::size_t index = 0; index < code.size(); ++index) {
      line += static_cast<int>(index) < text.length ? hex(code[index], 2) + " " : "   ";
    }
    return line + " " + text.text;
  }
  [[nodiscard]] std::string trace_registers() const override {
    std::string line;
    for (std::size_t index = 0; index < kNames.size(); ++index) {
      line += std::string(kNames[index]) + "=" + hex(pair(index), 4) + " ";
    }
    return line + "SP=" + hex(cpu_.sp(), 4) + " PS0=" + hex(cpu_.ps0(), 2) + " PS1=" + hex(cpu_.ps1(), 2);
  }

  Cpu& cpu_;
  const std::int64_t& clock_;
  Peek peek_;
};

} // namespace vitrine::cores
