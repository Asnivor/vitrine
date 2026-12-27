// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cpu_debug.h"
#include "devices/cpu/mcs48/mcs48_disasm.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// The debugger's services over a machine's one 8048, whose cycles the machine counts. R0 to R7 are the bank in use.
template <class Cpu>
class Mcs48Debug final : public CpuDebug {
public:
  using Peek = std::function<std::uint8_t(std::uint16_t)>;

  Mcs48Debug(Cpu& cpu, const std::int64_t& cycles, Peek peek) : cpu_(cpu), cycles_(cycles), peek_(std::move(peek)) {}

  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    std::vector<emu::RegisterValue> out = {{"PC", cpu_.pc(), 12},  {"A", cpu_.a(), 8},   {"PSW", cpu_.psw(), 8},
                                           {"T", cpu_.timer(), 8}, {"P1", cpu_.p1(), 8}, {"P2", cpu_.p2(), 8}};
    for (int index = 0; index < 8; ++index) {
      out.push_back({"R" + std::to_string(index), cpu_.reg(index), 8});
    }
    return out;
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    if (name == "PC") {
      cpu_.set_pc(static_cast<std::uint16_t>(value & 0xFFF));
    } else if (name == "A") {
      cpu_.set_a(static_cast<std::uint8_t>(value & 0xFF));
    } else if (name.size() == 2 && name[0] == 'R' && name[1] >= '0' && name[1] <= '7') {
      constexpr std::uint8_t kSecondBank = 0x10;
      constexpr std::size_t kSecondAt = 24;
      const auto index = static_cast<std::size_t>(name[1] - '0');
      cpu_.ram()[index + ((cpu_.psw() & kSecondBank) != 0 ? kSecondAt : 0)] = static_cast<std::uint8_t>(value & 0xFF);
    } else {
      return false;
    }
    return true;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(cycles_); }

  [[nodiscard]] std::string cpu_name() const override { return "8048"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    const auto at = static_cast<std::uint16_t>(address & 0xFFF);
    return devices::disassemble_mcs48(at, peek_(at), peek_(static_cast<std::uint16_t>((at + 1) & 0xFFF)));
  }
  [[nodiscard]] std::string trace_header() const override { return "8048 PC, instruction; A PSW R0 to R7 T P1 P2 CY"; }

private:
  [[nodiscard]] std::uint32_t stack_pointer() const override { return cpu_.psw() & 7u; }
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override {
    return hex(pc, 3) + "  " + disassemble(pc).text;
  }
  [[nodiscard]] std::string trace_registers() const override {
    std::string out = "A=" + hex(cpu_.a(), 2) + " PSW=" + hex(cpu_.psw(), 2);
    for (int index = 0; index < 8; ++index) {
      out += " R" + std::to_string(index) + "=" + hex(cpu_.reg(index), 2);
    }
    return out + " T=" + hex(cpu_.timer(), 2) + " P1=" + hex(cpu_.p1(), 2) + " P2=" + hex(cpu_.p2(), 2);
  }

  Cpu& cpu_;
  const std::int64_t& cycles_;
  Peek peek_;
};

} // namespace vitrine::cores
