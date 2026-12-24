// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cpu_debug.h"
#include "devices/cpu/scmp/scmp_disassembler.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// The debugger's services over a machine's one SC/MP, whose cycles the machine counts. PC is the address of the next
// instruction, not the pointer P0 (which is one less).
template <class Cpu>
class ScmpDebug final : public CpuDebug {
public:
  using Peek = std::function<std::uint8_t(std::uint16_t)>;

  ScmpDebug(Cpu& cpu, const std::int64_t& cycles, Peek peek) : cpu_(cpu), cycles_(cycles), peek_(std::move(peek)) {}

  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    return {{"PC", cpu_.next_pc(), 16}, {"P1", cpu_.P[1], 16}, {"P2", cpu_.P[2], 16}, {"P3", cpu_.P[3], 16},
            {"AC", cpu_.AC, 8},         {"E", cpu_.E, 8},      {"SR", cpu_.SR, 8}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto word = static_cast<std::uint16_t>(value & 0xFFFF);
    const auto byte = static_cast<std::uint8_t>(value & 0xFF);
    constexpr std::array<std::string_view, 3> kPointers{"P1", "P2", "P3"};
    for (std::size_t pointer = 0; pointer < kPointers.size(); ++pointer) {
      if (name == kPointers[pointer]) {
        cpu_.P[pointer + 1] = word;
        return true;
      }
    }
    if (name == "PC") {
      cpu_.set_next_pc(word);
    } else if (name == "AC") {
      cpu_.AC = byte;
    } else if (name == "E") {
      cpu_.E = byte;
    } else if (name == "SR") {
      cpu_.SR = byte;
    } else {
      return false;
    }
    return true;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(cycles_); }

  [[nodiscard]] std::string cpu_name() const override { return "SC/MP"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    auto instruction = devices::disassemble_scmp(static_cast<std::uint16_t>(address), peek_);
    return {std::move(instruction.text), instruction.length};
  }
  [[nodiscard]] std::string trace_header() const override { return "SC/MP PC, instruction; AC E SR P1 P2 P3 CY"; }

private:
  [[nodiscard]] std::uint32_t stack_pointer() const override { return cpu_.P[2]; } // by custom: it has no stack
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override {
    return hex(pc, 4) + "  " + devices::disassemble_scmp(static_cast<std::uint16_t>(pc), peek_).text;
  }
  [[nodiscard]] std::string trace_registers() const override {
    return "AC=" + hex(cpu_.AC, 2) + " E=" + hex(cpu_.E, 2) + " SR=" + hex(cpu_.SR, 2) + " P1=" + hex(cpu_.P[1], 4) +
           " P2=" + hex(cpu_.P[2], 4) + " P3=" + hex(cpu_.P[3], 4);
  }

  Cpu& cpu_;
  const std::int64_t& cycles_;
  Peek peek_;
};

} // namespace vitrine::cores
