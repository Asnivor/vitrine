// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/tms9900/tms9995.h"
#include "emu/services.h"

#include <cstdint>
#include <format>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores::tutor {

// The debugger's services (registers, listings, tracing and the execution hooks) over a TMS9995. The machine reports its
// instructions and data accesses.
template <class Cpu>
class Tms9995Debug final : public emu::Debuggable,
                           public emu::Disassembler,
                           public emu::Tracer,
                           public emu::ExecHooks {
public:
  using Peek = std::function<std::uint8_t(std::uint16_t)>;
  using Poke = std::function<void(std::uint16_t, std::uint8_t)>;

  Tms9995Debug(Cpu& cpu, const std::int64_t& clock, Peek peek, Poke poke)
      : cpu_(cpu), clock_(clock), peek_(std::move(peek)), poke_(std::move(poke)) {}

  // Before each instruction.
  void instruction() {
    if (!watching_) {
      return;
    }
    const std::uint16_t pc = cpu_.program_counter_;
    if (exec_hook_) {
      exec_hook_(pc);
    }
    if (step_hook_) {
      step_hook_({pc, cpu_.workspace_pointer_, false});
    }
    if (trace_sink_) {
      trace_sink_({std::format("{:04X} {}", pc, disassemble(pc).text),
                   std::format("WP:{:04X} ST:{:04X}", cpu_.workspace_pointer_, cpu_.status_)});
    }
  }
  void ram_access(std::uint16_t address, bool write) {
    if (ram_access_hook_) {
      ram_access_hook_(address, write);
    }
  }

  // ---- emu::Debuggable ----
  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    std::vector<emu::RegisterValue> values = {
        {"PC", cpu_.program_counter_, 16}, {"WP", cpu_.workspace_pointer_, 16}, {"ST", cpu_.status_, 16}};
    for (int number = 0; number < kRegisters; ++number) {
      values.push_back({std::format("R{}", number), word(register_at(number)), 16});
    }
    return values;
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto word = static_cast<std::uint16_t>(value & 0xFFFF);
    if (name == "PC") {
      cpu_.program_counter_ = word & 0xFFFE;
      return true;
    }
    if (name == "WP") {
      cpu_.workspace_pointer_ = word & 0xFFFE;
      return true;
    }
    if (name == "ST") {
      cpu_.status_ = word;
      return true;
    }
    for (int number = 0; number < kRegisters; ++number) {
      if (name == std::format("R{}", number)) {
        const std::uint16_t address = register_at(number);
        poke_(address, static_cast<std::uint8_t>(word >> 8));
        poke_(static_cast<std::uint16_t>(address + 1), static_cast<std::uint8_t>(word & 0xFF));
        return true;
      }
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(clock_); }

  // ---- emu::Disassembler ----
  [[nodiscard]] std::string cpu_name() const override { return "TMS9995"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    const auto at = static_cast<std::uint16_t>(address);
    int length = 0;
    auto text = Cpu::disassemble(at, word(at), word(static_cast<std::uint16_t>(at + 2)),
                                 word(static_cast<std::uint16_t>(at + 4)), length);
    return {std::move(text), length};
  }

  // ---- emu::Tracer ----
  [[nodiscard]] std::string trace_header() const override { return "TMS9995 PC, instruction; WP ST"; }
  void set_trace_sink(std::function<void(const emu::TraceLine&)> sink) override {
    trace_sink_ = std::move(sink);
    update_watching();
  }

  // ---- emu::ExecHooks ----
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override {
    exec_hook_ = std::move(hook);
    update_watching();
  }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_hook_ = std::move(hook);
    update_watching();
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_access_hook_ = std::move(hook);
    return true;
  }

private:
  static constexpr int kRegisters = 16;

  [[nodiscard]] std::uint16_t register_at(int number) const {
    return static_cast<std::uint16_t>(cpu_.workspace_pointer_ + number * 2);
  }
  [[nodiscard]] std::uint16_t word(std::uint16_t address) const {
    return static_cast<std::uint16_t>((peek_(address) << 8) | peek_(static_cast<std::uint16_t>(address + 1)));
  }
  void update_watching() {
    watching_ = static_cast<bool>(trace_sink_) || static_cast<bool>(exec_hook_) || static_cast<bool>(step_hook_);
  }

  Cpu& cpu_;
  const std::int64_t& clock_;
  Peek peek_;
  Poke poke_;
  std::function<void(const emu::TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool watching_ = false;
};

} // namespace vitrine::cores::tutor
