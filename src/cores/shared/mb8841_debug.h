// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cpu_debug.h"
#include "devices/cpu/mb88xx/mb88xx_disassembler.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {

// The debugger's services over Fujitsu's MB8841.
template <class Cpu>
class Mb8841Debug final : public CpuDebug {
public:
  Mb8841Debug(Cpu& cpu, const std::int64_t& cycles) : cpu_(cpu), cycles_(cycles) {}

  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    return {{"PC", cpu_.pc(), 11}, {"A", cpu_.a(), 4},     {"X", cpu_.x(), 4},
            {"Y", cpu_.y(), 4},    {"T", cpu_.timer(), 8}, {"CZS", cpu_.flags(), 3}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto small = static_cast<std::uint8_t>(value & 0x0F);
    if (name == "PC") {
      cpu_.set_pc(static_cast<std::uint16_t>(value & Cpu::kPcMask));
    } else if (name == "A") {
      cpu_.set_a(small);
    } else if (name == "X") {
      cpu_.set_x(small);
    } else if (name == "Y") {
      cpu_.set_y(small);
    } else if (name == "CZS") {
      cpu_.set_flags(small);
    } else {
      return false;
    }
    return true;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(cycles_); }

  [[nodiscard]] std::string cpu_name() const override { return "MB8841"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    const auto instruction = decode(static_cast<std::uint32_t>(address & Cpu::kPcMask));
    return {instruction.text, static_cast<int>(instruction.length)};
  }
  [[nodiscard]] std::string trace_header() const override { return "MB8841 PC, instruction; A X Y CZS CY"; }

private:
  [[nodiscard]] devices::Mb88xxInstruction decode(std::uint32_t at) const {
    return devices::disassemble_mb88xx(static_cast<std::uint16_t>(at), cpu_.rom_byte(at), cpu_.rom_byte(at + 1));
  }
  [[nodiscard]] std::uint32_t stack_pointer() const override { return 0; } // it isn't in the memory
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override {
    return hex(pc, 3) + "  " + decode(pc).text;
  }
  [[nodiscard]] std::string trace_registers() const override {
    return "A=" + hex(cpu_.a(), 1) + " X=" + hex(cpu_.x(), 1) + " Y=" + hex(cpu_.y(), 1) +
           " CZS=" + hex(cpu_.flags(), 1);
  }

  Cpu& cpu_;
  const std::int64_t& cycles_;
};

} // namespace vitrine::cores
