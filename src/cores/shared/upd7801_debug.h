// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cpu_debug.h"
#include "devices/cpu/upd7801/upd7801_disassembler.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// The debugger's services over a machine's one uPD7801 (devices::Upd7801) or uPD7810, whose states the machine counts.
template <class Cpu, auto kDisassemble = &devices::disassemble_upd7801>
class Upd7801Debug final : public CpuDebug {
public:
  using Peek = std::function<std::uint8_t(std::uint16_t)>;

  Upd7801Debug(Cpu& cpu, const std::int64_t& states, Peek peek, std::string_view name = "uPD7801")
      : cpu_(cpu), states_(states), peek_(std::move(peek)), name_(name) {}

  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    std::vector<emu::RegisterValue> out = {{"PC", cpu_.pc, 16}, {"SP", cpu_.sp, 16}, {"PSW", cpu_.psw, 8}};
    for (std::size_t index = 0; index < kNames.size(); ++index) {
      out.push_back({std::string(1, kNames[index]), cpu_.r[index], 8});
    }
    for (std::size_t index = 0; index < kNames.size(); ++index) {
      out.push_back({std::string(1, kNames[index]) + "'", cpu_.shadow[index], 8});
    }
    if constexpr (kIsWide) {
      out.push_back({"EA", cpu_.ea, 16});
      out.push_back({"EA'", cpu_.shadow_ea, 16});
    }
    return out;
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto byte = static_cast<std::uint8_t>(value & 0xFF);
    if constexpr (kIsWide) {
      if (name == "EA" || name == "EA'") {
        (name.size() == 2 ? cpu_.ea : cpu_.shadow_ea) = static_cast<std::uint16_t>(value & 0xFFFF);
        return true;
      }
    }
    if (name == "PC") {
      cpu_.pc = static_cast<std::uint16_t>(value & 0xFFFF);
    } else if (name == "SP") {
      cpu_.sp = static_cast<std::uint16_t>(value & 0xFFFF);
    } else if (name == "PSW") {
      cpu_.psw = byte;
    } else {
      const std::size_t index = name.empty() ? std::string_view::npos : kNames.find(name[0]);
      const bool second = name.size() == 2 && name[1] == '\'';
      if (index == std::string_view::npos || (name.size() != 1 && !second)) {
        return false;
      }
      (second ? cpu_.shadow : cpu_.r)[index] = byte;
    }
    return true;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(states_); }

  [[nodiscard]] std::string cpu_name() const override { return name_; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    auto instruction = kDisassemble(static_cast<std::uint16_t>(address), peek_);
    return {std::move(instruction.text), instruction.length};
  }
  [[nodiscard]] std::string trace_header() const override {
    return name_ + " PC, opcode bytes, instruction; V A B C D E H L SP PSW CY";
  }

private:
  static constexpr std::string_view kNames = "VABCDEHL";                 // as Cpu's registers are numbered
  static constexpr bool kIsWide = requires(Cpu& cpu) { cpu.shadow_ea; }; // with an accumulator of 16 bits

  [[nodiscard]] std::uint32_t stack_pointer() const override { return cpu_.sp; }
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override {
    constexpr std::size_t kTextColumn = 18;
    const auto instruction = disassemble(pc);
    std::string line = hex(pc, 4) + " ";
    for (int index = 0; index < instruction.length; ++index) {
      line += " " + hex(peek_(static_cast<std::uint16_t>(pc + static_cast<std::uint32_t>(index))), 2);
    }
    line.resize(kTextColumn, ' ');
    return line + instruction.text;
  }
  [[nodiscard]] std::string trace_registers() const override {
    std::string out;
    for (std::size_t index = 0; index < kNames.size(); ++index) {
      out += std::string(1, kNames[index]) + "=" + hex(cpu_.r[index], 2) + " ";
    }
    if constexpr (kIsWide) {
      out += "EA=" + hex(cpu_.ea, 4) + " ";
    }
    return out + "SP=" + hex(cpu_.sp, 4) + " PSW=" + hex(cpu_.psw, 2);
  }

  Cpu& cpu_;
  const std::int64_t& states_;
  Peek peek_;
  std::string name_;
};

} // namespace vitrine::cores
