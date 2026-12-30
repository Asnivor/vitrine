// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/handhelds/running_order.h"
#include "cores/shared/cpu_debug.h"
#include "devices/cpu/sm510/sm510.h"
#include "devices/cpu/sm510/sm510_disassembler.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {

// The debugger's services over a processor of the SM510's family, with addresses in the order that a page runs in
// (RunningOrder). A page's last place is never reached, and comes last.
template <class Cpu>
class Sm510Debug final : public CpuDebug {
public:
  Sm510Debug(Cpu& cpu, devices::Sm510Model model, const std::int64_t& cycles)
      : cpu_(cpu), model_(model), cycles_(cycles) {}

  [[nodiscard]] static const handhelds::RunningOrder& order() {
    static const handhelds::RunningOrder kOrder(kPlaces, [](std::uint16_t place) {
      const std::uint16_t next = devices::sm510_next_place(place);
      return next != 0 ? next : std::uint16_t{kPlaces - 1};
    });
    return kOrder;
  }

  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    return {{"PC", order().order(cpu_.next_address()), 12},
            {"A", cpu_.accumulator(), 4},
            {"B", cpu_.ram_address(), 8},
            {"C", cpu_.carry() ? 1u : 0u, 1},
            {"DIV", cpu_.divider(), 16}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    if (name == "PC") {
      cpu_.set_next_address(static_cast<std::uint16_t>(order().address(static_cast<std::uint32_t>(value & 0xFFF))));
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
    switch (model_) {
    case devices::Sm510Model::Sm5a:
      return "SM5A";
    case devices::Sm510Model::Sm510:
      return "SM510";
    case devices::Sm510Model::Sm511:
      return "SM511";
    case devices::Sm510Model::Sm512:
      break;
    }
    return "SM512";
  }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    const auto instruction = decoded(static_cast<std::uint32_t>(address & 0xFFF));
    return {instruction.text, instruction.length};
  }
  [[nodiscard]] std::string trace_header() const override {
    return cpu_name() + " PC (in running order), instruction; A B C";
  }

private:
  static constexpr std::uint16_t kPlaces = 64;

  [[nodiscard]] std::uint32_t stack_pointer() const override { return 0; } // the returns are registers
  [[nodiscard]] static std::uint16_t in_order(std::uint16_t address) {
    return static_cast<std::uint16_t>(order().order(address));
  }
  [[nodiscard]] std::uint8_t byte(std::uint32_t at) const {
    return cpu_.peek_rom(static_cast<std::uint16_t>(order().address(at & 0xFFF)));
  }
  [[nodiscard]] devices::Sm510Instruction decoded(std::uint32_t at) const {
    return devices::disassemble_sm510(model_, byte(at), byte(at + 1), in_order);
  }
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override {
    return hex(pc, 3) + "  " + decoded(pc).text;
  }
  [[nodiscard]] std::string trace_registers() const override {
    return "A=" + hex(cpu_.accumulator(), 1) + " B=" + hex(cpu_.ram_address(), 2) +
           " C=" + hex(cpu_.carry() ? 1 : 0, 1);
  }

  Cpu& cpu_;
  devices::Sm510Model model_;
  const std::int64_t& cycles_;
};

} // namespace vitrine::cores
