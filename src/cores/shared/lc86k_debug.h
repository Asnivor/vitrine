// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cpu_debug.h"
#include "devices/cpu/lc86k/lc86k.h"
#include "devices/cpu/lc86k/lc86k_disassembler.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// The debugger's services over a machine's LC86K. `clock` is the machine's, and `peek` reads the program's space.
template <class Cpu>
class Lc86kDebug final : public CpuDebug {
public:
  using Peek = std::function<std::uint8_t(std::uint16_t)>;

  Lc86kDebug(Cpu& cpu, const std::int64_t& clock, Peek peek) : cpu_(cpu), clock_(clock), peek_(std::move(peek)) {}

  // ---- emu::Debuggable ----
  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    std::vector<emu::RegisterValue> values;
    for (std::size_t index = 0; index < kNames.size(); ++index) {
      values.push_back({kNames[index], cpu_.look(place(index)), 8});
    }
    values.push_back({"PC", cpu_.pc(), 16});
    return values;
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    if (name == "PC") {
      cpu_.set_pc(static_cast<std::uint16_t>(value & 0xFFFF));
      return true;
    }
    for (std::size_t index = 0; index < kNames.size(); ++index) {
      if (name == kNames[index]) {
        cpu_.write(place(index), static_cast<std::uint8_t>(value & 0xFF));
        return true;
      }
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(clock_); }

  // ---- emu::Disassembler ----
  [[nodiscard]] std::string cpu_name() const override { return "LC86K"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    const auto at = static_cast<std::uint16_t>(address & 0xFFFF);
    const auto text = devices::lc86k_disassemble(at, code_at(at));
    return {text.text, text.length};
  }

  [[nodiscard]] std::string trace_header() const override { return "PC, opcodes, instruction; the registers"; }

private:
  using Code = std::array<std::uint8_t, devices::kLc86kLongest>;
  static constexpr std::array<const char*, 7> kNames = {"ACC", "PSW", "B", "C", "TRL", "TRH", "SP"};

  // They stand in this order in the data's space.
  [[nodiscard]] static std::uint16_t place(std::size_t index) { return static_cast<std::uint16_t>(0x100 + index); }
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
    const auto text = devices::lc86k_disassemble(at, code);
    std::string line = hex(pc, 4) + "  ";
    for (std::size_t index = 0; index < code.size(); ++index) {
      line += static_cast<int>(index) < text.length ? hex(code[index], 2) + " " : "   ";
    }
    return line + " " + text.text;
  }
  [[nodiscard]] std::string trace_registers() const override {
    std::string line;
    for (std::size_t index = 0; index < kNames.size(); ++index) {
      line += std::string(index == 0 ? "" : " ") + kNames[index] + "=" + hex(cpu_.look(place(index)), 2);
    }
    return line;
  }

  Cpu& cpu_;
  const std::int64_t& clock_;
  Peek peek_;
};

} // namespace vitrine::cores
