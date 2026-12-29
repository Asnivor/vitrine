// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/handhelds/running_order.h"
#include "cores/shared/cpu_debug.h"
#include "devices/cpu/upd777/upd777.h"
#include "devices/cpu/upd777/upd777_disassembler.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {

// The debugger's services over a uPD777. Addresses are in the order that a page runs in (RunningOrder), and a jump's
// text gives the place that it goes to in both ways.
class Upd777Debug final : public CpuDebug {
public:
  using Cpu = devices::Upd777;

  Upd777Debug(Cpu& cpu, const std::int64_t& cycles)
      : cpu_(cpu), cycles_(cycles), order_(kPlaces, [](std::uint16_t place) {
          const std::uint16_t next = Cpu::after(place);
          return next == 0 ? kUnreached : next;
        }) {}

  [[nodiscard]] const handhelds::RunningOrder& order() const { return order_; }

  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    const auto a = cpu_.a();
    return {{"PC", order_.order(cpu_.pc()), 11},
            {"A1", a[0], 7},
            {"A2", a[1], 7},
            {"A3", a[2], 7},
            {"A4", a[3], 7},
            {"H", cpu_.h(), 5},
            {"L", cpu_.l(), 2},
            {"SK", cpu_.skips() ? 1u : 0u, 1},
            {"LINE", static_cast<std::uint64_t>(cpu_.line()), 9}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    if (name == "PC") {
      cpu_.set_pc(static_cast<std::uint16_t>(order_.address(static_cast<std::uint32_t>(value & 0x7FF))));
    } else if (name == "H") {
      cpu_.set_h(static_cast<std::uint8_t>(value & 31));
    } else if (name == "L") {
      cpu_.set_l(static_cast<std::uint8_t>(value & 3));
    } else if (name.size() == 2 && name[0] == 'A' && name[1] >= '1' && name[1] <= '4') {
      cpu_.a()[static_cast<std::size_t>(name[1] - '1')] = static_cast<std::uint8_t>(value & 0x7F);
    } else {
      return false;
    }
    return true;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(cycles_); }

  [[nodiscard]] std::string cpu_name() const override { return "uPD777"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    return {text(static_cast<std::uint32_t>(address & 0x7FF)), 1};
  }
  [[nodiscard]] std::string trace_header() const override {
    return "uPD777 PC (in running order), instruction; A1 to A4 H L line CY";
  }

private:
  static constexpr std::size_t kPlaces = 128;
  static constexpr std::uint16_t kUnreached = 0x7F; // the counter never comes to a page's last place

  [[nodiscard]] std::uint32_t stack_pointer() const override { return static_cast<std::uint32_t>(3 - cpu_.depth()); }
  [[nodiscard]] std::string text(std::uint32_t at) const {
    const auto address = static_cast<std::uint16_t>(order_.address(at));
    const std::uint16_t word = cpu_.word(address);
    std::string written = devices::disassemble_upd777(word, address);
    if (word >= 0x800) {
      const std::uint32_t half = word < 0xC00 ? address & 0x400u : 0u;
      written += " (here " + hex(order_.order(half | (word & 0x3FFu)), 3) + ")";
    }
    return written;
  }
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override { return hex(pc, 3) + "  " + text(pc); }
  [[nodiscard]] std::string trace_registers() const override {
    std::string out;
    for (const std::uint8_t value : cpu_.a())
      out += hex(value, 2) + " ";
    return out + "H=" + hex(cpu_.h(), 2) + " L=" + hex(cpu_.l(), 1) + " line " + std::to_string(cpu_.line());
  }

  Cpu& cpu_;
  const std::int64_t& cycles_;
  handhelds::RunningOrder order_;
};

} // namespace vitrine::cores
