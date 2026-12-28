// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cpu_debug.h"
#include "cores/tms1000/tms1000_debug.h"
#include "cores/vfdgames/debug.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::selectagame {

// The debugger's services over the processor of whichever cartridge is in.
template <class Hitachi, class Tms>
class ConsoleDebug final : public CpuDebug {
public:
  ConsoleDebug(Hitachi& hitachi, Tms& tms, const devices::Tms1000Program& program, const std::int64_t& cycles)
      : hitachi_(hitachi, cycles), tms_(tms, program, cycles) {}

  void choose(bool tms) { is_tms_ = tms; }
  [[nodiscard]] const vfdgames::Hmcs40Debug<Hitachi>& hitachi() const { return hitachi_; }
  [[nodiscard]] const Tms1000Debug<Tms>& tms() const { return tms_; }

  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override { return chosen().registers(); }
  bool set_register(std::string_view name, std::uint64_t value) override {
    return is_tms_ ? tms_.set_register(name, value) : hitachi_.set_register(name, value);
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return chosen().total_cycles(); }
  [[nodiscard]] std::string cpu_name() const override { return chosen().cpu_name(); }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    return chosen().disassemble(address);
  }
  [[nodiscard]] std::string trace_header() const override {
    return cpu_name() + " PC (in running order), instruction; registers CY";
  }

private:
  [[nodiscard]] const CpuDebug& chosen() const {
    return is_tms_ ? static_cast<const CpuDebug&>(tms_) : static_cast<const CpuDebug&>(hitachi_);
  }
  [[nodiscard]] std::uint32_t stack_pointer() const override { return 0; } // the returns are registers in both
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override {
    return hex(pc, 3) + "  " + disassemble(pc).text;
  }
  [[nodiscard]] std::string trace_registers() const override {
    std::string out;
    for (const emu::RegisterValue& value : registers()) {
      if (value.name != "PC") {
        out += (out.empty() ? "" : " ") + value.name + "=" + hex(static_cast<std::uint32_t>(value.value), 1);
      }
    }
    return out;
  }

  vfdgames::Hmcs40Debug<Hitachi> hitachi_;
  Tms1000Debug<Tms> tms_;
  bool is_tms_ = false;
};

} // namespace vitrine::cores::selectagame
