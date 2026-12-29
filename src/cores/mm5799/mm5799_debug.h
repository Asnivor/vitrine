// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/handhelds/running_order.h"
#include "cores/shared/cpu_debug.h"
#include "devices/cpu/mm5799/mm5799.h"
#include "devices/cpu/mm5799/mm5799_disassembler.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {

// The debugger's services over an MM5799. Addresses are in the order that a page runs in (RunningOrder); a jump's text
// has the chip's own, and after it where that is here.
template <class Cpu>
class Mm5799Debug final : public CpuDebug {
public:
  Mm5799Debug(Cpu& cpu, const std::int64_t& cycles)
      : cpu_(cpu), cycles_(cycles), order_(kPlaces, devices::mm5799_next_place) {}

  [[nodiscard]] const handhelds::RunningOrder& order() const { return order_; }

  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    return {{"PC", order_.order(cpu_.pc()), 11},
            {"A", cpu_.a(), 4},
            {"H", cpu_.h(), 4},
            {"B", cpu_.b(), 7},
            {"C", cpu_.carry() ? 1u : 0u, 1}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    if (name == "PC") {
      cpu_.set_pc(static_cast<std::uint16_t>(order_.address(static_cast<std::uint32_t>(value & Cpu::kPcMask))));
    } else if (name == "A") {
      cpu_.set_a(static_cast<std::uint8_t>(value & 0x0F));
    } else if (name == "H") {
      cpu_.set_h(static_cast<std::uint8_t>(value & 0x0F));
    } else if (name == "B") {
      cpu_.set_b(static_cast<std::uint8_t>(value & 0x7F));
    } else if (name == "C") {
      cpu_.set_carry((value & 1) != 0);
    } else {
      return false;
    }
    return true;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(cycles_); }

  [[nodiscard]] std::string cpu_name() const override { return "MM5799"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    const auto at = static_cast<std::uint32_t>(address & Cpu::kPcMask);
    return {text(at), Cpu::has_argument(byte(at)) ? 2 : 1};
  }
  [[nodiscard]] std::string trace_header() const override {
    return "MM5799 PC (in running order), instruction; A H B C CY";
  }

private:
  static constexpr std::uint32_t kPlaces = 0x40;

  [[nodiscard]] std::uint8_t byte(std::uint32_t at) const {
    return cpu_.rom_byte(static_cast<std::uint16_t>(order_.address(at & Cpu::kPcMask)));
  }
  [[nodiscard]] std::string text(std::uint32_t at) const {
    const std::uint8_t opcode = byte(at);
    // the byte after it is in the same page, whose end runs into its beginning
    const std::uint8_t argument = byte((at & ~(kPlaces - 1)) | ((at + 1) & (kPlaces - 1)));
    std::string written = devices::disassemble_mm5799(opcode, argument);
    constexpr std::uint8_t kFirstJump = 0x80;
    constexpr std::uint8_t kLong = 0x60;
    if (opcode >= kFirstJump || (opcode & 0xF0) == kLong) {
      const std::uint32_t place = (opcode >= kFirstJump ? opcode : argument) & (kPlaces - 1);
      written += " (here " + hex(order_.order(place), 2) + ")";
    }
    return written;
  }
  [[nodiscard]] std::uint32_t stack_pointer() const override { return 0; } // the returns are registers
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override { return hex(pc, 3) + "  " + text(pc); }
  [[nodiscard]] std::string trace_registers() const override {
    return "A=" + hex(cpu_.a(), 1) + " H=" + hex(cpu_.h(), 1) + " B=" + hex(cpu_.b(), 2) +
           " C=" + hex(cpu_.carry() ? 1 : 0, 1);
  }

  Cpu& cpu_;
  const std::int64_t& cycles_;
  handhelds::RunningOrder order_;
};

} // namespace vitrine::cores
