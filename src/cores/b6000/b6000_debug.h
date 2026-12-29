// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/handhelds/running_order.h"
#include "cores/shared/cpu_debug.h"
#include "devices/cpu/b6000/b6000.h"
#include "devices/cpu/b6000/b6000_disassembler.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {

// The debugger's services over a B6000 or B6100, with addresses in the order that a page runs in (RunningOrder).
template <class Cpu>
class B6000Debug final : public CpuDebug {
public:
  B6000Debug(Cpu& cpu, devices::B6000Model model, const std::int64_t& cycles)
      : cpu_(cpu), model_(model), cycles_(cycles), order_(kPlaces, devices::b6000_next_place) {}

  [[nodiscard]] const handhelds::RunningOrder& order() const { return order_; }

  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    return {{"PC", order_.order(cpu_.next_address()), 12},
            {"A", cpu_.accumulator(), 4},
            {"B", cpu_.ram_address(), 8},
            {"C", cpu_.carry() ? 1u : 0u, 1}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    if (name == "PC") {
      cpu_.set_next_address(static_cast<std::uint16_t>(order_.address(static_cast<std::uint32_t>(value & 0x3FF))));
    } else if (name == "A") {
      cpu_.set_accumulator(static_cast<std::uint8_t>(value & 0x0F));
    } else if (name == "C") {
      cpu_.set_carry((value & 1) != 0);
    } else {
      return false;
    }
    return true;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(cycles_); }

  [[nodiscard]] std::string cpu_name() const override {
    return model_ == devices::B6000Model::B6000 ? "B6000" : "B6100";
  }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    return {text(static_cast<std::uint32_t>(address & 0x3FF)), 1};
  }
  [[nodiscard]] std::string trace_header() const override {
    return cpu_name() + " PC (in running order), instruction; A B C CY";
  }

private:
  static constexpr std::size_t kPlaces = 64;

  [[nodiscard]] std::uint32_t stack_pointer() const override { return 0; } // the one return is a register
  [[nodiscard]] std::string text(std::uint32_t at) const {
    const std::uint8_t opcode = cpu_.peek_rom(static_cast<std::uint16_t>(order_.address(at)));
    std::string written = devices::disassemble_b6000(model_, opcode);
    if (opcode >= 0x80) { // TRA
      written += " (here " + hex(order_.order(opcode & 0x3Fu), 2) + ")";
    }
    return written;
  }
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override { return hex(pc, 3) + "  " + text(pc); }
  [[nodiscard]] std::string trace_registers() const override {
    return "A=" + hex(cpu_.accumulator(), 1) + " B=" + hex(cpu_.ram_address(), 2) +
           " C=" + hex(cpu_.carry() ? 1 : 0, 1);
  }

  Cpu& cpu_;
  devices::B6000Model model_;
  const std::int64_t& cycles_;
  handhelds::RunningOrder order_;
};

} // namespace vitrine::cores
