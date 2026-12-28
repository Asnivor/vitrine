// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cpu_debug.h"
#include "devices/cpu/amis2000/amis2000_disassembler.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {

// The debugger's services over a chip of AMI's S2000 family.
template <class Cpu>
class AmiS2000Debug final : public CpuDebug {
public:
  AmiS2000Debug(Cpu& cpu, const std::int64_t& cycles) : cpu_(cpu), cycles_(cycles) {}

  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    return {{"PC", cpu_.pc(), 11},
            {"ACC", cpu_.acc(), 4},
            {"B", cpu_.b(), 7},
            {"E", cpu_.e(), 4},
            {"C", cpu_.carry() ? 1u : 0u, 1}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    if (name == "PC") {
      cpu_.set_pc(static_cast<std::uint16_t>(value & Cpu::kPcMask));
    } else if (name == "ACC") {
      cpu_.set_acc(static_cast<std::uint8_t>(value & 0xF));
    } else if (name == "B") {
      cpu_.set_b(static_cast<std::uint8_t>(value & 0x7F));
    } else if (name == "E") {
      cpu_.set_e(static_cast<std::uint8_t>(value & 0xF));
    } else if (name == "C") {
      cpu_.set_carry((value & 1) != 0);
    } else {
      return false;
    }
    return true;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(cycles_); }

  [[nodiscard]] std::string cpu_name() const override { return "S2000"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    return {text(static_cast<std::uint32_t>(address & Cpu::kPcMask)), 1};
  }
  [[nodiscard]] std::string trace_header() const override { return "S2000 PC, instruction; ACC B (BU, BL) E C CY"; }

private:
  [[nodiscard]] std::string text(std::uint32_t at) const {
    return devices::disassemble_amis2000(static_cast<std::uint16_t>(at), cpu_.rom_byte(at));
  }
  [[nodiscard]] std::uint32_t stack_pointer() const override { return 0; } // it isn't in the memory
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override { return hex(pc, 3) + "  " + text(pc); }
  [[nodiscard]] std::string trace_registers() const override {
    return "ACC=" + hex(cpu_.acc(), 1) + " B=" + hex(cpu_.b(), 2) + " E=" + hex(cpu_.e(), 1) +
           " C=" + hex(cpu_.carry() ? 1 : 0, 1);
  }

  Cpu& cpu_;
  const std::int64_t& cycles_;
};

} // namespace vitrine::cores
