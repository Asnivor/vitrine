// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/cdp1802/cdp1802_disassembler.h"
#include "emu/services.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// The debugger's services (registers, disassembly, tracing and the execution hooks) over a machine's one CDP1802. The
// machine owns one, hands it out from query_service(), and reports its instructions, data accesses and port writes.
template <class Cpu>
class Cdp1802Debug final : public emu::Debuggable, public emu::Disassembler, public emu::Tracer, public emu::ExecHooks {
public:
  using Peek = std::function<std::uint8_t(std::uint16_t)>;

  // `clock` is the machine's running count of the CPU's clocks.
  Cdp1802Debug(Cpu& cpu, Peek peek, const std::int64_t& clock) : cpu_(cpu), peek_(std::move(peek)), clock_(clock) {}

  // ---- what the machine reports ----
  // Before each instruction; `interrupt` when it is the first of an interrupt's routine.
  void instruction(std::uint16_t pc, bool interrupt) {
    if (!watching_) {
      return;
    }
    if (trace_sink_) {
      trace(pc, interrupt);
    }
    if (exec_hook_) {
      exec_hook_(pc);
    }
    if (step_hook_) {
      step_hook_({pc, cpu_.R[kStackRegister], interrupt});
    }
  }
  void ram_access(std::uint16_t address, bool write) {
    if (ram_access_hook_) {
      ram_access_hook_(address, write);
    }
  }
  void port_write(int port, std::uint8_t value) {
    if (port_write_hook_) {
      port_write_hook_(static_cast<std::uint64_t>(port), value);
    }
  }

  // ---- emu::Debuggable ----
  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    std::vector<emu::RegisterValue> list = {{"PC", cpu_.pc(), 16}};
    for (std::size_t index = 0; index < cpu_.R.size(); ++index) {
      list.push_back({"R" + hex(static_cast<std::uint32_t>(index), 1), cpu_.R[index], 16});
    }
    list.push_back({"D", cpu_.D, 8});
    list.push_back({"DF", cpu_.DF ? 1u : 0u, 1});
    list.push_back({"P", cpu_.P, 4});
    list.push_back({"X", cpu_.X, 4});
    list.push_back({"T", cpu_.T, 8});
    list.push_back({"IE", cpu_.IE ? 1u : 0u, 1});
    list.push_back({"Q", cpu_.Q ? 1u : 0u, 1});
    return list;
  }

  bool set_register(std::string_view name, std::uint64_t value) override {
    if (name == "PC") {
      cpu_.R[cpu_.P] = static_cast<std::uint16_t>(value & 0xFFFF);
    } else if (name == "D") {
      cpu_.D = static_cast<std::uint8_t>(value & 0xFF);
    } else if (name == "DF") {
      cpu_.DF = (value & 1) != 0;
    } else if (name == "P") {
      cpu_.P = static_cast<std::uint8_t>(value & 0xF);
    } else if (name == "X") {
      cpu_.X = static_cast<std::uint8_t>(value & 0xF);
    } else if (name == "T") {
      cpu_.T = static_cast<std::uint8_t>(value & 0xFF);
    } else if (name == "IE") {
      cpu_.IE = (value & 1) != 0;
    } else {
      for (std::size_t index = 0; index < cpu_.R.size(); ++index) {
        if (name == "R" + hex(static_cast<std::uint32_t>(index), 1)) {
          cpu_.R[index] = static_cast<std::uint16_t>(value & 0xFFFF);
          return true;
        }
      }
      return false; // Q drives a line, so only the program sets it
    }
    return true;
  }

  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(clock_); }

  // ---- emu::Disassembler ----
  [[nodiscard]] std::string cpu_name() const override { return "CDP1802"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    auto instruction = devices::disassemble_cdp1802(static_cast<std::uint16_t>(address), peek_);
    return {std::move(instruction.text), instruction.length};
  }

  // ---- emu::Tracer ----
  [[nodiscard]] std::string trace_header() const override {
    return "CDP1802 PC, opcode bytes, instruction; D DF P X, R(X), R2, Q IE CY";
  }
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
  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) override {
    port_write_hook_ = std::move(hook);
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_access_hook_ = std::move(hook);
    return true;
  }

private:
  static constexpr std::size_t kStackRegister = 2; // the one interrupts store through

  static std::string hex(std::uint32_t value, int digits) {
    static constexpr char kDigits[] = "0123456789ABCDEF";
    std::string out(static_cast<std::size_t>(digits), '0');
    for (int index = digits - 1; index >= 0; --index) {
      out[static_cast<std::size_t>(index)] = kDigits[value & 0xF];
      value >>= 4;
    }
    return out;
  }

  void update_watching() {
    watching_ = static_cast<bool>(trace_sink_) || static_cast<bool>(exec_hook_) || static_cast<bool>(step_hook_);
  }

  void trace(std::uint16_t pc, bool interrupt) {
    if (interrupt) {
      trace_sink_({"====IRQ====", {}});
    }
    constexpr std::size_t kTextColumn = 16;
    const auto instruction = devices::disassemble_cdp1802(pc, peek_);
    std::string line = hex(pc, 4) + " ";
    for (int index = 0; index < instruction.length; ++index) {
      line += " " + hex(peek_(static_cast<std::uint16_t>(pc + index)), 2);
    }
    line.resize(kTextColumn, ' ');
    line += instruction.text;
    trace_sink_({line, "D=" + hex(cpu_.D, 2) + " DF=" + hex(cpu_.DF ? 1 : 0, 1) + " P=" + hex(cpu_.P, 1) +
                           " X=" + hex(cpu_.X, 1) + " RX=" + hex(cpu_.R[cpu_.X], 4) +
                           " R2=" + hex(cpu_.R[kStackRegister], 4) + " Q=" + hex(cpu_.Q ? 1 : 0, 1) +
                           " IE=" + hex(cpu_.IE ? 1 : 0, 1) + " CY=" + std::to_string(clock_)});
  }

  Cpu& cpu_;
  Peek peek_;
  const std::int64_t& clock_;
  std::function<void(const emu::TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool watching_ = false;
};

} // namespace vitrine::cores
