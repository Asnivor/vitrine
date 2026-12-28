// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cpu_debug.h"
#include "devices/cpu/m6805/m6805_disassembler.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// The debugger's services over a machine's one 6805 (devices::Mc6805r2), whose cycles the machine counts.
template <class Cpu>
class M6805Debug final : public CpuDebug {
public:
  M6805Debug(Cpu& cpu, const std::int64_t& cycles, std::string_view name) : cpu_(cpu), cycles_(cycles), name_(name) {}

  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    return {
        {"PC", cpu_.pc(), 16}, {"SP", cpu_.sp(), 8}, {"CC", cpu_.flags(), 8}, {"A", cpu_.a(), 8}, {"X", cpu_.x(), 8}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    if (name == "PC") {
      cpu_.set_pc(static_cast<std::uint16_t>(value & 0xFFFF));
    } else if (name == "A") {
      cpu_.set_a(static_cast<std::uint8_t>(value & 0xFF));
    } else if (name == "X") {
      cpu_.set_x(static_cast<std::uint8_t>(value & 0xFF));
    } else {
      return false;
    }
    return true;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(cycles_); }

  [[nodiscard]] std::string cpu_name() const override { return name_; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    auto instruction = devices::disassemble_m6805(static_cast<std::uint16_t>(address),
                                                  [this](std::uint16_t place) { return cpu_.peek(place); });
    return {std::move(instruction.text), instruction.length};
  }
  [[nodiscard]] std::string trace_header() const override {
    return name_ + " PC, opcode bytes, instruction; A X SP CC CY";
  }

private:
  [[nodiscard]] std::uint32_t stack_pointer() const override { return cpu_.sp(); }
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override {
    constexpr std::size_t kTextColumn = 16;
    const auto instruction = disassemble(pc);
    std::string line = hex(pc, 4) + " ";
    for (int index = 0; index < instruction.length; ++index) {
      line += " " + hex(cpu_.peek(static_cast<std::uint16_t>(pc + static_cast<std::uint32_t>(index))), 2);
    }
    line.resize(kTextColumn, ' ');
    return line + instruction.text;
  }
  [[nodiscard]] std::string trace_registers() const override {
    return "A=" + hex(cpu_.a(), 2) + " X=" + hex(cpu_.x(), 2) + " SP=" + hex(cpu_.sp(), 2) +
           " CC=" + hex(cpu_.flags(), 2);
  }

  Cpu& cpu_;
  const std::int64_t& cycles_;
  std::string name_;
};

} // namespace vitrine::cores
