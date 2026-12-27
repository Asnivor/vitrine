// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/handhelds/running_order.h"
#include "cores/shared/cpu_debug.h"
#include "devices/cpu/tms1000/tms1000_instructions.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {

// The debugger's services over a TMS1000 or one of its relations. Addresses are in the order that a page runs in
// (RunningOrder); a jump's text gives the place it goes to in both ways.
template <class Cpu>
class Tms1000Debug final : public CpuDebug {
public:
  Tms1000Debug(Cpu& cpu, const devices::Tms1000Program& program, const std::int64_t& cycles)
      : cpu_(cpu), program_(program), cycles_(cycles),
        order_(std::size_t{1} << program.traits().counter_bits, [&](std::uint16_t place) {
          return devices::tms1000_next_counter(place, program.traits().counter_bits);
        }) {}

  [[nodiscard]] const handhelds::RunningOrder& order() const { return order_; }

  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    return {{"PC", order_.order(cpu_.next_address()), 12},
            {"A", cpu_.accumulator(), 4},
            {"X", cpu_.x(), 4},
            {"Y", cpu_.y(), 4},
            {"S", cpu_.status() ? 1u : 0u, 1},
            {"SL", cpu_.status_latch() ? 1u : 0u, 1},
            {"R", cpu_.r_lines(), 16},
            {"O", cpu_.o_lines(), 16}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto nibble = static_cast<std::uint8_t>(value & 0x0F);
    if (name == "PC") {
      cpu_.set_next_address(static_cast<std::uint16_t>(order_.address(static_cast<std::uint32_t>(value & 0xFFF))));
    } else if (name == "A") {
      cpu_.set_accumulator(nibble);
    } else if (name == "X") {
      cpu_.set_x(nibble);
    } else if (name == "Y") {
      cpu_.set_y(nibble);
    } else {
      return false;
    }
    return true;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(cycles_); }

  [[nodiscard]] std::string cpu_name() const override { return program_.traits().name; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    return {text(static_cast<std::uint32_t>(address & 0xFFF)), 1};
  }
  [[nodiscard]] std::string trace_header() const override {
    return std::string(program_.traits().name) + " PC (in running order), instruction; A X Y S SL R O CY";
  }

private:
  [[nodiscard]] std::uint32_t stack_pointer() const override { return 0; } // the returns are registers
  [[nodiscard]] std::string text(std::uint32_t at) const {
    const std::uint16_t opcode = program_.opcode(static_cast<std::uint16_t>(order_.address(at)));
    const devices::Tms1000Instruction& instruction = program_.instruction(opcode, false);
    std::string written = devices::disassemble_tms1000(program_.model(), opcode);
    if ((instruction.fixed & (devices::Tms1000Instruction::kBranch | devices::Tms1000Instruction::kCall)) != 0) {
      const std::uint32_t places = 1u << program_.traits().counter_bits;
      written += " (here " + hex(order_.order(opcode & (places - 1)), 2) + ")";
    }
    return written;
  }
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override { return hex(pc, 3) + "  " + text(pc); }
  [[nodiscard]] std::string trace_registers() const override {
    return "A=" + hex(cpu_.accumulator(), 1) + " X=" + hex(cpu_.x(), 1) + " Y=" + hex(cpu_.y(), 1) +
           " S=" + hex(cpu_.status() ? 1 : 0, 1) + " SL=" + hex(cpu_.status_latch() ? 1 : 0, 1) +
           " R=" + hex(cpu_.r_lines(), 4) + " O=" + hex(cpu_.o_lines(), 4);
  }

  Cpu& cpu_;
  const devices::Tms1000Program& program_;
  const std::int64_t& cycles_;
  handhelds::RunningOrder order_;
};

} // namespace vitrine::cores
