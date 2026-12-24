// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cpu_debug.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {

// The debugger's services over a machine's one 68000, whose cycles the machine counts. The CPU is the machine's own copy
// of Moira, so its type comes from there.
template <class Cpu>
class M68000Debug final : public CpuDebug {
public:
  M68000Debug(Cpu& cpu, const std::int64_t& cycles) : cpu_(cpu), cycles_(cycles) {}

  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    std::vector<emu::RegisterValue> values;
    for (int index = 0; index < kRegisters; ++index) {
      values.push_back({"D" + std::to_string(index), cpu_.getD(index), 32});
    }
    for (int index = 0; index < kRegisters; ++index) {
      values.push_back({"A" + std::to_string(index), cpu_.getA(index), 32});
    }
    values.push_back({"PC", cpu_.getPC(), 32});
    values.push_back({"SR", cpu_.getSR(), 16});
    return values;
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto word = static_cast<std::uint32_t>(value & 0xFFFFFFFF);
    if (name == "PC") {
      cpu_.jump(word);
      return true;
    }
    if (name == "SR") {
      cpu_.setSR(static_cast<std::uint16_t>(value & 0xFFFF));
      return true;
    }
    if (name.size() != 2 || name[1] < '0' || name[1] >= '0' + kRegisters) {
      return false;
    }
    if (name[0] == 'D') {
      cpu_.setD(name[1] - '0', word);
    } else if (name[0] == 'A') {
      cpu_.setA(name[1] - '0', word);
    } else {
      return false;
    }
    return true;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(cycles_); }

  [[nodiscard]] std::string cpu_name() const override { return "68000"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    int length = 0;
    auto text = cpu_.disassemble("%i", static_cast<std::uint32_t>(address), &length);
    return {std::move(text), length};
  }
  [[nodiscard]] std::string trace_header() const override { return "68000 PC, instruction; SR D0-D7 A0-A7 CY"; }

private:
  static constexpr int kRegisters = 8; // of each kind

  [[nodiscard]] std::uint32_t stack_pointer() const override { return cpu_.getA(kRegisters - 1); }
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override {
    return hex(pc, 6) + "  " + disassemble(pc).text;
  }
  [[nodiscard]] std::string trace_registers() const override {
    std::string text = "SR=" + hex(cpu_.getSR(), 4);
    for (int index = 0; index < kRegisters; ++index) {
      text += " D" + std::to_string(index) + "=" + hex(cpu_.getD(index), 8);
    }
    for (int index = 0; index < kRegisters; ++index) {
      text += " A" + std::to_string(index) + "=" + hex(cpu_.getA(index), 8);
    }
    return text;
  }

  Cpu& cpu_;
  const std::int64_t& cycles_;
};

} // namespace vitrine::cores
