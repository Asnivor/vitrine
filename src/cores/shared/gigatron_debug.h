// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cpu_debug.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {

// The debugger services over the Gigatron TTL processor.
template <class Cpu>
class GigatronDebug final : public CpuDebug {
public:
  // The ROM: an instruction and its operand to a word.
  GigatronDebug(Cpu& cpu, std::span<const std::uint8_t> rom) : cpu_(cpu), rom_(rom) {}

  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    return {{"PC", cpu_.pc(), 16}, {"A", cpu_.ac(), 8}, {"X", cpu_.x(), 8}, {"Y", cpu_.y(), 8}, {"OUT", cpu_.out(), 8}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto byte = static_cast<std::uint8_t>(value & 0xFF);
    if (name == "PC") {
      cpu_.set_pc(static_cast<std::uint16_t>(value & 0xFFFF));
    } else if (name == "A") {
      cpu_.set_ac(byte);
    } else if (name == "X") {
      cpu_.set_x(byte);
    } else if (name == "Y") {
      cpu_.set_y(byte);
    } else if (name == "OUT") {
      cpu_.set_out(byte);
    } else {
      return false;
    }
    return true;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return cpu_cycles_; }
  void add_cycles(std::uint64_t cycles) { cpu_cycles_ += cycles; }
  [[nodiscard]] std::string cpu_name() const override { return "Gigatron"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    return {listing(static_cast<std::uint16_t>(address)), 1};
  }
  [[nodiscard]] std::string trace_header() const override { return "Gigatron PC, instruction; A X Y OUT CY"; }

private:
  [[nodiscard]] std::uint32_t stack_pointer() const override { return 0; }
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override {
    return hex(pc, 4) + "  " + listing(static_cast<std::uint16_t>(pc));
  }
  [[nodiscard]] std::string trace_registers() const override {
    return "A=" + hex(cpu_.ac(), 2) + " X=" + hex(cpu_.x(), 2) + " Y=" + hex(cpu_.y(), 2) +
           " OUT=" + hex(cpu_.out(), 2);
  }
  // The notation of the Gigatron's own assembler.
  [[nodiscard]] std::string listing(std::uint16_t address) const {
    const std::uint8_t instruction = rom_[std::size_t{address} * 2];
    const std::string operand = "$" + hex(rom_[std::size_t{address} * 2 + 1], 2);
    const int operation = instruction >> 5;
    const int mode = instruction >> 2 & 7;
    const int bus = instruction & 3;
    const std::array<std::string, 8> places{
        "[" + operand + "]", "[x]",    "[y," + operand + "]", "[y,x]", "[" + operand + "]", "[" + operand + "]",
        "[" + operand + "]", "[y,x++]"};
    const auto& place = places[static_cast<std::size_t>(mode)];
    const std::array<std::string, 4> sources{operand, operation == 7 ? "[" + operand + "]" : place, "ac", "in"};
    const auto& source = sources[static_cast<std::size_t>(bus)];
    if (operation == 7) {
      static constexpr std::array<const char*, 8> kJumps{"jmp y,", "bgt ", "blt ", "bne ",
                                                         "beq ",   "bge ", "ble ", "bra "};
      return kJumps[static_cast<std::size_t>(mode)] + source;
    }
    static constexpr std::array<const char*, 7> kNames{"ld ", "anda ", "ora ", "xora ", "adda ", "suba ", "st "};
    static constexpr std::array<const char*, 8> kTargets{"", "", "", "", ",x", ",y", ",out", ",out"};
    const std::string name = kNames[static_cast<std::size_t>(operation)];
    if (operation == 6) { // to the RAM, and the accumulator to X or Y as well
      return name + (bus == 2 ? "" : (bus == 1 ? "$00" : source) + ",") + place +
             (mode == 4 || mode == 5 ? kTargets[static_cast<std::size_t>(mode)] : "");
    }
    return name + source + kTargets[static_cast<std::size_t>(mode)];
  }

  Cpu& cpu_;
  std::span<const std::uint8_t> rom_;
  std::uint64_t cpu_cycles_ = 0;
};

} // namespace vitrine::cores
