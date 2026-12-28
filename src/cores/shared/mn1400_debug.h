// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cpu_debug.h"
#include "devices/cpu/mn1400/mn1400.h"
#include "devices/cpu/mn1400/mn1400_disassembler.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {

// The debugger's services over an MN1400.
template <class Cpu>
class Mn1400Debug final : public CpuDebug {
public:
  Mn1400Debug(Cpu& cpu, const std::int64_t& cycles) : cpu_(cpu), cycles_(cycles) {}

  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    return {
        {"PC", cpu_.pc(), 11}, {"A", cpu_.a(), 4}, {"X", cpu_.x(), 4}, {"Y", cpu_.y(), 4}, {"PS", cpu_.status(), 3}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto digit = static_cast<std::uint8_t>(value & 0x0F);
    if (name == "PC") {
      cpu_.set_pc(static_cast<std::uint16_t>(value & 0x7FF));
    } else if (name == "A") {
      cpu_.set_a(digit);
    } else if (name == "X") {
      cpu_.set_x(digit);
    } else if (name == "Y") {
      cpu_.set_y(digit);
    } else if (name == "PS") {
      cpu_.set_status(digit);
    } else {
      return false;
    }
    return true;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(cycles_); }

  [[nodiscard]] std::string cpu_name() const override { return "MN1400"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    const auto at = static_cast<std::uint32_t>(address & 0x7FF);
    return {text(at), Cpu::has_argument(byte(at)) ? 2 : 1};
  }
  [[nodiscard]] std::string trace_header() const override {
    return "MN1400 PC, instruction; A X Y PS (4 own, 2 C, 1 Z) CY";
  }

private:
  [[nodiscard]] std::uint8_t byte(std::uint32_t at) const { return cpu_.rom()[at % cpu_.rom().size()]; }
  [[nodiscard]] std::string text(std::uint32_t at) const {
    return devices::disassemble_mn1400(static_cast<std::uint16_t>(at), byte(at), byte(at + 1));
  }
  [[nodiscard]] std::uint32_t stack_pointer() const override { return 0; } // it isn't in the memory
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override { return hex(pc, 3) + "  " + text(pc); }
  [[nodiscard]] std::string trace_registers() const override {
    return "A=" + hex(cpu_.a(), 1) + " X=" + hex(cpu_.x(), 1) + " Y=" + hex(cpu_.y(), 1) +
           " PS=" + hex(cpu_.status(), 1);
  }

  Cpu& cpu_;
  const std::int64_t& cycles_;
};

} // namespace vitrine::cores
