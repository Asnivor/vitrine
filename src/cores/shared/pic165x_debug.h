// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cpu_debug.h"
#include "devices/cpu/pic165x/pic165x_disassembler.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {

// The debugger's services over a PIC1650 or PIC1655. An address is that of a word.
template <class Cpu>
class Pic165xDebug final : public CpuDebug {
public:
  Pic165xDebug(Cpu& cpu, const std::int64_t& cycles) : cpu_(cpu), cycles_(cycles) {}

  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    return {{"PC", cpu_.pc(), 9},
            {"W", cpu_.w(), 8},
            {"STATUS", cpu_.status(), 8},
            {"FSR", cpu_.fsr(), 8},
            {"RTCC", cpu_.counter(), 8}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto byte = static_cast<std::uint8_t>(value & 0xFF);
    if (name == "PC") {
      cpu_.set_pc(static_cast<std::uint16_t>(value & kLastWord));
    } else if (name == "W") {
      cpu_.set_w(byte);
    } else if (name == "STATUS") {
      cpu_.set_status(byte);
    } else if (name == "FSR") {
      cpu_.set_fsr(byte);
    } else if (name == "RTCC") {
      cpu_.set_counter(byte);
    } else {
      return false;
    }
    return true;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(cycles_); }

  [[nodiscard]] std::string cpu_name() const override { return "PIC165x"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    return {decoded(static_cast<std::uint32_t>(address)), 1};
  }
  [[nodiscard]] std::string trace_header() const override { return "PIC165x PC, instruction; W STATUS FSR RTCC"; }

private:
  static constexpr std::uint32_t kLastWord = 0x1FF;

  [[nodiscard]] std::string decoded(std::uint32_t address) const {
    const auto rom = cpu_.rom();
    const std::size_t at = std::size_t{address & kLastWord} * 2;
    return devices::disassemble_pic165x(static_cast<std::uint16_t>(rom[at] | (rom[at + 1] << 8)));
  }
  [[nodiscard]] std::uint32_t stack_pointer() const override { return 0; }
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override {
    return hex(pc, 3) + "  " + decoded(pc);
  }
  [[nodiscard]] std::string trace_registers() const override {
    return "W=" + hex(cpu_.w(), 2) + " STATUS=" + hex(cpu_.status(), 2) + " FSR=" + hex(cpu_.fsr(), 2) +
           " RTCC=" + hex(cpu_.counter(), 2);
  }

  Cpu& cpu_;
  const std::int64_t& cycles_;
};

} // namespace vitrine::cores
