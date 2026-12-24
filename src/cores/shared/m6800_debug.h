// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/m6801/m6801_disassembler.h"
#include "emu/services.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// The debugger's services (registers, disassembly, tracing and the execution hooks) over a machine's one MC6800
// (devices::M6800). The machine owns one, offers it, and reports its instructions, interrupts and data accesses; a
// write to a device counts as a port's.
template <class Cpu>
class M6800Debug final : public emu::Debuggable, public emu::Disassembler, public emu::Tracer, public emu::ExecHooks {
public:
  using Peek = std::function<std::uint8_t(std::uint16_t)>;

  M6800Debug(Cpu& cpu, Peek peek) : cpu_(cpu), peek_(std::move(peek)) {}

  // ---- what the machine reports ----
  // An interrupt was taken: the next instruction is the first of its routine.
  void interrupt() { interrupted_ = true; }
  // Before each instruction.
  void instruction(std::uint16_t pc) {
    const bool interrupt = interrupted_;
    interrupted_ = false;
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
      step_hook_({pc, cpu_.S, interrupt});
    }
  }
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
    return {{"A", cpu_.A, 8},  {"B", cpu_.B, 8},   {"CC", cpu_.CC, 8},
            {"X", cpu_.X, 16}, {"SP", cpu_.S, 16}, {"PC", cpu_.PC, 16}};
  }

  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto word = static_cast<std::uint16_t>(value & 0xFFFF);
    const auto byte = static_cast<std::uint8_t>(value & 0xFF);
    if (name == "A") {
      cpu_.A = byte;
    } else if (name == "B") {
      cpu_.B = byte;
    } else if (name == "CC") {
      cpu_.CC = byte;
    } else if (name == "X") {
      cpu_.X = word;
    } else if (name == "SP") {
      cpu_.S = word;
    } else if (name == "PC") {
      cpu_.PC = word;
    } else {
      return false;
    }
    return true;
  }

  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(cpu_.cycles()); }

  // ---- emu::Disassembler ----
  [[nodiscard]] std::string cpu_name() const override { return "6800"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    const auto at = static_cast<std::uint16_t>(address);
    if (Cpu::added_by_6801(peek_(at))) {
      return {"ILLEGAL", 1};
    }
    auto instruction = devices::disassemble_m6801(at, peek_);
    return {std::move(instruction.text), instruction.length};
  }

  // ---- emu::Tracer ----
  [[nodiscard]] std::string trace_header() const override {
    return "6800 PC, opcode bytes, instruction; A B CC X SP PC CY";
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
    const auto instruction = disassemble(pc);
    std::string line = hex(pc, 4) + " ";
    for (int index = 0; index < instruction.length; ++index) {
      line += " " + hex(peek_(static_cast<std::uint16_t>(pc + index)), 2);
    }
    line.resize(kTextColumn, ' ');
    line += instruction.text;
    trace_sink_({line, "A=" + hex(cpu_.A, 2) + " B=" + hex(cpu_.B, 2) + " CC=" + hex(cpu_.CC, 2) +
                           " X=" + hex(cpu_.X, 4) + " SP=" + hex(cpu_.S, 4) + " PC=" + hex(pc, 4) +
                           " CY=" + std::to_string(cpu_.cycles())});
  }

  Cpu& cpu_;
  Peek peek_;
  std::function<void(const emu::TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool watching_ = false;
  bool interrupted_ = false;
};

} // namespace vitrine::cores
