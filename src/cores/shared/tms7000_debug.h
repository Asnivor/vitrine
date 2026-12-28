// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cpu_debug.h"
#include "devices/cpu/tms7000/tms7000_disassembler.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// The debugger services over a TMS7000-family CPU.
template <class Cpu>
class Tms7000Debug final : public CpuDebug {
public:
  using Peek = std::function<std::uint8_t(std::uint16_t)>;

  Tms7000Debug(Cpu& cpu, Peek peek) : cpu_(cpu), peek_(std::move(peek)) {}

  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    return {{"PC", cpu_.pc(), 16}, {"SP", cpu_.sp(), 8}, {"ST", cpu_.sr(), 8}, {"A", cpu_.a(), 8}, {"B", cpu_.b(), 8}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto byte = static_cast<std::uint8_t>(value & 0xFF);
    if (name == "PC") {
      cpu_.set_pc(static_cast<std::uint16_t>(value & 0xFFFF));
    } else if (name == "SP") {
      cpu_.set_sp(byte);
    } else if (name == "ST") {
      cpu_.set_sr(byte);
    } else if (name == "A") {
      cpu_.set_a(byte);
    } else if (name == "B") {
      cpu_.set_b(byte);
    } else {
      return false;
    }
    return true;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return cpu_.total_cycles(); }
  [[nodiscard]] std::string cpu_name() const override { return "TMS7000"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    auto instruction = devices::disassemble_tms7000(static_cast<std::uint16_t>(address), peek_, cpu_.variant());
    return {std::move(instruction.text), instruction.length};
  }
  [[nodiscard]] std::string trace_header() const override { return "TMS7000 PC, instruction; SP ST A B CY"; }

private:
  [[nodiscard]] std::uint32_t stack_pointer() const override { return cpu_.sp(); }
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override {
    auto instruction = devices::disassemble_tms7000(static_cast<std::uint16_t>(pc), peek_, cpu_.variant());
    return hex(pc, 4) + "  " + instruction.text;
  }
  [[nodiscard]] std::string trace_registers() const override {
    return "SP=" + hex(cpu_.sp(), 2) + " ST=" + hex(cpu_.sr(), 2) + " A=" + hex(cpu_.a(), 2) + " B=" + hex(cpu_.b(), 2);
  }

  Cpu& cpu_;
  Peek peek_;
};

} // namespace vitrine::cores
