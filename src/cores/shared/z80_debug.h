// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "emu/services.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// The debugger's services (registers, disassembly, tracing and the execution hooks) over a machine's one Z80. The
// machine owns one, hands it out from query_service(), and reports its data accesses and port writes to it.
template <class Cpu>
class Z80Debug final : public emu::Debuggable, public emu::Disassembler, public emu::Tracer, public emu::ExecHooks {
public:
  using Peek = std::function<std::uint8_t(std::uint16_t)>;

  Z80Debug(Cpu& cpu, Peek peek) : cpu_(cpu), peek_(std::move(peek)) {}

  // ---- what the machine reports ----
  void ram_access(std::uint16_t address, bool write) {
    if (ram_access_hook_) {
      ram_access_hook_(address, write);
    }
  }
  void port_write(std::uint16_t port, std::uint8_t value) {
    if (port_write_hook_) {
      port_write_hook_(port, value);
    }
  }

  // ---- emu::Debuggable ----
  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    using C = Cpu;
    const auto pair = [this](std::uint16_t low, std::uint16_t high) -> std::uint64_t { return cpu_.reg16(low, high); };
    return {{"A", cpu_.Regs[C::A], 8},
            {"F", cpu_.Regs[C::F], 8},
            {"AF", pair(C::F, C::A), 16},
            {"BC", pair(C::C, C::B), 16},
            {"DE", pair(C::E, C::D), 16},
            {"HL", pair(C::L, C::H), 16},
            {"IX", pair(C::Ixl, C::Ixh), 16},
            {"IY", pair(C::Iyl, C::Iyh), 16},
            {"SP", pair(C::SPl, C::SPh), 16},
            {"PC", pair(C::PCl, C::PCh), 16},
            {"I", cpu_.Regs[C::I], 8},
            {"R", cpu_.Regs[C::R], 8},
            {"Shadow AF", pair(C::F_s, C::A_s), 16},
            {"Shadow BC", pair(C::C_s, C::B_s), 16},
            {"Shadow DE", pair(C::E_s, C::D_s), 16},
            {"Shadow HL", pair(C::L_s, C::H_s), 16},
            {"IM", static_cast<std::uint64_t>(cpu_.InterruptMode()), 8},
            {"IFF1", cpu_.IFF1() ? 1u : 0u, 1},
            {"IFF2", cpu_.IFF2() ? 1u : 0u, 1}};
  }

  bool set_register(std::string_view name, std::uint64_t value) override {
    using C = Cpu;
    struct Pair {
      std::string_view name;
      std::uint16_t low;
      std::uint16_t high;
    };
    static constexpr Pair kPairs[] = {{"AF", C::F, C::A},     {"BC", C::C, C::B},     {"DE", C::E, C::D},
                                      {"HL", C::L, C::H},     {"IX", C::Ixl, C::Ixh}, {"IY", C::Iyl, C::Iyh},
                                      {"SP", C::SPl, C::SPh}, {"PC", C::PCl, C::PCh}};
    for (const auto& pair : kPairs) {
      if (name == pair.name) {
        cpu_.set_reg16(pair.low, pair.high, static_cast<std::uint16_t>(value));
        return true;
      }
    }
    struct Single {
      std::string_view name;
      std::uint16_t index;
    };
    static constexpr Single kSingles[] = {{"A", C::A}, {"F", C::F}, {"I", C::I}, {"R", C::R}};
    for (const auto& single : kSingles) {
      if (name == single.name) {
        cpu_.Regs[single.index] = static_cast<std::uint8_t>(value & 0xFF);
        return true;
      }
    }
    return false;
  }

  [[nodiscard]] std::uint64_t total_cycles() const override {
    return static_cast<std::uint64_t>(cpu_.TotalExecutedCycles);
  }

  // ---- emu::Disassembler ----
  [[nodiscard]] std::string cpu_name() const override { return "Z80"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    const auto at = static_cast<std::uint16_t>(address);
    auto instruction =
        Cpu::kNextInstructions ? devices::disassemble_z80n(at, peek_) : devices::disassemble_z80(at, peek_);
    return {std::move(instruction.text), instruction.length};
  }

  // ---- emu::Tracer ----
  [[nodiscard]] std::string trace_header() const override { return devices::kZ80TraceHeader; }
  void set_trace_sink(std::function<void(const emu::TraceLine&)> sink) override {
    trace_sink_ = std::move(sink);
    hook_cpu();
  }

  // ---- emu::ExecHooks ----
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override {
    exec_hook_ = std::move(hook);
    hook_cpu();
  }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_hook_ = std::move(hook);
    hook_cpu();
    return true;
  }
  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) override {
    port_write_hook_ = std::move(hook);
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_access_hook_ = std::move(hook);
    return true;
  }

private:
  void hook_cpu() {
    if (!trace_sink_ && !exec_hook_ && !step_hook_) {
      cpu_.TraceCallback = nullptr;
      return;
    }
    cpu_.TraceCallback = [this](const char* event) {
      if (event != nullptr) {
        if (trace_sink_) {
          trace_sink_({event, {}});
        }
        interrupt_taken_ = true;
        return;
      }
      const std::uint16_t pc = cpu_.reg16(Cpu::PCl, Cpu::PCh);
      if (trace_sink_) {
        trace_sink_({devices::z80_trace_disassembly(pc, peek_), devices::z80_trace_registers(cpu_)});
      }
      if (exec_hook_) {
        exec_hook_(pc);
      }
      if (step_hook_) {
        step_hook_({pc, cpu_.reg16(Cpu::SPl, Cpu::SPh), interrupt_taken_});
      }
      interrupt_taken_ = false;
    };
  }

  Cpu& cpu_;
  Peek peek_;
  std::function<void(const emu::TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;
};

} // namespace vitrine::cores
