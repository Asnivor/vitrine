// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>

namespace vitrine::cores {

// What the debugger's services share whatever the CPU: the hooks, and what the machine reports to them. A CPU's own
// class adds its registers, its disassembler and the two halves of a trace's line.
class CpuDebug : public emu::Debuggable, public emu::Disassembler, public emu::Tracer, public emu::ExecHooks {
public:
  // ---- what the machine reports ----
  // Before each instruction; `interrupt` when it is the first of an interrupt's routine.
  void instruction(std::uint32_t pc, bool interrupt) {
    if (watching_) [[unlikely]] { // apart, so that the question alone goes into a machine's loop
      report(pc, interrupt);
    }
  }
  void report(std::uint32_t pc, bool interrupt) {
    if (trace_sink_) {
      if (interrupt) {
        trace_sink_({"====IRQ====", {}});
      }
      trace_sink_({trace_instruction(pc), trace_registers() + " CY=" + std::to_string(total_cycles())});
    }
    if (exec_hook_) {
      exec_hook_(pc);
    }
    if (step_hook_) {
      step_hook_({pc, stack_pointer(), interrupt});
    }
  }
  // Somebody wants to be told of each instruction: a CPU that runs many at a time has to go one by one.
  [[nodiscard]] bool watching() const { return watching_; }
  void ram_access(std::uint32_t address, bool write) {
    if (ram_access_hook_) {
      ram_access_hook_(address, write);
    }
  }
  void port_write(std::uint32_t port, std::uint8_t value) {
    if (port_write_hook_) {
      port_write_hook_(port, value);
    }
  }

  // ---- emu::Tracer ----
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

protected:
  [[nodiscard]] virtual std::uint32_t stack_pointer() const = 0;
  [[nodiscard]] virtual std::string trace_instruction(std::uint32_t pc) const = 0;
  [[nodiscard]] virtual std::string trace_registers() const = 0;

  [[nodiscard]] static std::string hex(std::uint32_t value, int digits) {
    static constexpr char kDigits[] = "0123456789ABCDEF";
    std::string out(static_cast<std::size_t>(digits), '0');
    for (int index = digits - 1; index >= 0; --index) {
      out[static_cast<std::size_t>(index)] = kDigits[value & 0xF];
      value >>= 4;
    }
    return out;
  }

private:
  void update_watching() {
    watching_ = static_cast<bool>(trace_sink_) || static_cast<bool>(exec_hook_) || static_cast<bool>(step_hook_);
  }

  std::function<void(const emu::TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool watching_ = false;
};

} // namespace vitrine::cores
