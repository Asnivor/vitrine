// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/handhelds/running_order.h"
#include "cores/shared/cpu_debug.h"
#include "devices/cpu/hmcs40/hmcs40_disassembler.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::vfdgames {

// The debugger's services over a processor of the HMCS40 family. Its addresses are of words, in the order that a page
// runs in (RunningOrder).
template <class Cpu>
class Hmcs40Debug final : public CpuDebug {
public:
  Hmcs40Debug(Cpu& cpu, const std::int64_t& cycles) : cpu_(cpu), cycles_(cycles) {}

  [[nodiscard]] static const handhelds::RunningOrder& order() {
    static const handhelds::RunningOrder kOrder(64, Cpu::following, 0x3F);
    return kOrder;
  }
  [[nodiscard]] std::uint32_t place(std::uint16_t address) const { return order().order(address); }
  // The program as bytes in the debugger's order, two to a word with the low one first.
  [[nodiscard]] std::vector<std::uint8_t> listing() const {
    std::vector<std::uint8_t> bytes;
    for (std::size_t at = 0; at < cpu_.program_words(); ++at) {
      const std::uint16_t word = opcode(static_cast<std::uint32_t>(at));
      bytes.push_back(static_cast<std::uint8_t>(word & 0xFF));
      bytes.push_back(static_cast<std::uint8_t>(word >> 8));
    }
    return bytes;
  }

  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    return {{"PC", place(cpu_.next_address()), 12},
            {"A", cpu_.a(), 4},
            {"B", cpu_.b(), 4},
            {"X", cpu_.x(), 4},
            {"Y", cpu_.y(), 4},
            {"SPX", cpu_.spx(), 4},
            {"SPY", cpu_.spy(), 4},
            {"C", cpu_.carry() ? 1u : 0u, 1},
            {"S", cpu_.status() ? 1u : 0u, 1},
            {"TC", cpu_.timer(), 4}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    if (name == "PC") {
      cpu_.set_next_address(static_cast<std::uint16_t>(order().address(static_cast<std::uint32_t>(value & 0xFFF))));
    } else if (name == "A") {
      cpu_.set_a(static_cast<std::uint8_t>(value & 0xF));
    } else if (name == "B") {
      cpu_.set_b(static_cast<std::uint8_t>(value & 0xF));
    } else if (name == "C") {
      cpu_.set_carry((value & 1) != 0);
    } else {
      return false;
    }
    return true;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(cycles_); }

  [[nodiscard]] std::string cpu_name() const override { return "HMCS40"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    return {text(static_cast<std::uint32_t>(address & 0xFFF)), 1};
  }
  [[nodiscard]] std::string trace_header() const override {
    return "HMCS40 PC (in running order), instruction; A B X Y C S CY";
  }

private:
  [[nodiscard]] static std::uint16_t in_order(std::uint16_t place_in_page) {
    return static_cast<std::uint16_t>(order().order(place_in_page));
  }
  [[nodiscard]] std::uint16_t opcode(std::uint32_t at) const {
    return cpu_.opcode(static_cast<std::uint16_t>(order().address(at)));
  }
  [[nodiscard]] std::string text(std::uint32_t at) const { return devices::disassemble_hmcs40(opcode(at), in_order); }
  [[nodiscard]] std::uint32_t stack_pointer() const override { return 0; } // the returns are registers
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override { return hex(pc, 3) + "  " + text(pc); }
  [[nodiscard]] std::string trace_registers() const override {
    return "A=" + hex(cpu_.a(), 1) + " B=" + hex(cpu_.b(), 1) + " X=" + hex(cpu_.x(), 1) + " Y=" + hex(cpu_.y(), 1) +
           " C=" + hex(cpu_.carry() ? 1 : 0, 1) + " S=" + hex(cpu_.status() ? 1 : 0, 1);
  }

  Cpu& cpu_;
  const std::int64_t& cycles_;
};

} // namespace vitrine::cores::vfdgames
