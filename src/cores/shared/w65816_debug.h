// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cpu_debug.h"
#include "devices/cpu/w65816/w65816_disassembler.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// The debugger's services over a machine's 65C816. An immediate operand's length depends on the processor's M and X
// flags: the listing takes them as they are at the moment.
template <class Cpu>
class W65816Debug final : public CpuDebug {
public:
  using Peek = std::function<std::uint8_t(std::uint32_t)>;

  W65816Debug(Cpu& cpu, Peek peek) : cpu_(cpu), peek_(std::move(peek)) {}

  // ---- emu::Debuggable ----
  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    return {{"PC", program_counter(), 24},
            {"A", cpu_.a, 16},
            {"X", cpu_.x, 16},
            {"Y", cpu_.y, 16},
            {"S", cpu_.s, 16},
            {"D", cpu_.d, 16},
            {"DBR", cpu_.dbr, 8},
            {"P", cpu_.p, 8},
            {"E", cpu_.e ? 1U : 0U, 1}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto word = static_cast<std::uint16_t>(value & 0xFFFF);
    const auto byte = static_cast<std::uint8_t>(value & 0xFF);
    if (name == "PC") {
      cpu_.pc = word;
      cpu_.pbr = static_cast<std::uint8_t>(value >> 16 & 0xFF);
    } else if (name == "A") {
      cpu_.a = word;
    } else if (name == "X") {
      cpu_.x = word;
    } else if (name == "Y") {
      cpu_.y = word;
    } else if (name == "S") {
      cpu_.s = word;
    } else if (name == "D") {
      cpu_.d = word;
    } else if (name == "DBR") {
      cpu_.dbr = byte;
    } else if (name == "P") {
      cpu_.set_p(byte);
    } else if (name == "E") {
      cpu_.set_e(value != 0);
    } else {
      return false;
    }
    return true;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return cpu_.cycles; }

  // ---- emu::Disassembler ----
  [[nodiscard]] std::string cpu_name() const override { return "65C816"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    auto instruction = decode(static_cast<std::uint32_t>(address & 0xFFFFFF));
    return {std::move(instruction.text), instruction.length};
  }

  // ---- emu::Tracer ----
  [[nodiscard]] std::string trace_header() const override {
    return "65C816 PC, opcode bytes, instruction; A X Y S D DBR P E CY";
  }

protected:
  [[nodiscard]] std::uint32_t stack_pointer() const override { return cpu_.s; }
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override {
    constexpr std::size_t kTextColumn = 21;
    const auto instruction = decode(pc);
    std::string line = hex(pc, 6) + " ";
    for (int index = 0; index < instruction.length; ++index) {
      line += " " + hex(peek_((pc & 0xFF0000) | ((pc + static_cast<std::uint32_t>(index)) & 0xFFFF)), 2);
    }
    line.resize(kTextColumn, ' ');
    return line + instruction.text;
  }
  [[nodiscard]] std::string trace_registers() const override {
    return "A=" + hex(cpu_.a, 4) + " X=" + hex(cpu_.x, 4) + " Y=" + hex(cpu_.y, 4) + " S=" + hex(cpu_.s, 4) +
           " D=" + hex(cpu_.d, 4) + " DBR=" + hex(cpu_.dbr, 2) + " P=" + hex(cpu_.p, 2) + (cpu_.e ? " E=1" : " E=0");
  }

private:
  [[nodiscard]] std::uint32_t program_counter() const { return static_cast<std::uint32_t>(cpu_.pbr) << 16 | cpu_.pc; }
  [[nodiscard]] devices::W65816Disassembly decode(std::uint32_t address) const {
    return devices::disassemble_w65816(address, peek_, cpu_.e || (cpu_.p & Cpu::kMemory8) != 0,
                                       cpu_.e || (cpu_.p & Cpu::kIndex8) != 0);
  }

  Cpu& cpu_;
  Peek peek_;
};

} // namespace vitrine::cores
