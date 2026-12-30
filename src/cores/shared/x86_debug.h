// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/x86/x86_disassembler.h"
#include "devices/cpu/x86/x86_trace.h"
#include "emu/services.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// The debugger's services for a machine with an 8086, 8088, V20 or V30, or an 80286. `Cpu` is its I808x, NecV30 or
// X86Core; `peek` reads a linear address without side effects.
template <class Cpu>
class X86Debug final : public emu::Debuggable, public emu::Disassembler, public emu::Tracer, public emu::ExecHooks {
public:
  using Peek = std::function<std::uint8_t(std::uint32_t)>;

  X86Debug(Cpu& cpu, Peek peek, devices::X86Isa isa, std::string name)
      : cpu_(cpu), peek_(std::move(peek)), isa_(isa), name_(std::move(name)) {}

  // ---- what the machine reports ----
  // Before each instruction.
  void instruction(bool interrupt) {
    if (!watching_) {
      return;
    }
    const std::uint32_t address = code_base() + cpu_.ip();
    if (trace_sink_) {
      if (interrupt) {
        trace_sink_({"====IRQ====", {}});
      }
      trace_sink_({devices::x86_trace_disassembly(cpu_, code_reader(), isa_), devices::x86_trace_registers(cpu_)});
    }
    if (exec_hook_) {
      exec_hook_(address);
    }
    if (step_hook_) {
      step_hook_({address, segment_base(Cpu::kSs) + cpu_.regs[Cpu::kSp], interrupt});
    }
  }
  void port_write(std::uint16_t port, std::uint8_t value) {
    if (port_write_hook_) {
      port_write_hook_(port, value);
    }
  }

  // ---- emu::Debuggable ----
  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override { return devices::x86_registers(cpu_); }
  bool set_register(std::string_view name, std::uint64_t value) override {
    return devices::set_x86_register(cpu_, name, value);
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return cpu_.cycles(); }

  // ---- emu::Disassembler ----
  [[nodiscard]] std::string cpu_name() const override { return name_; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    const std::uint32_t offset = static_cast<std::uint32_t>(address) - code_base();
    auto line = devices::disassemble_as_cpu(cpu_, offset, code_reader(), isa_);
    return {std::move(line.text), line.length};
  }

  // ---- emu::Tracer ----
  [[nodiscard]] std::string trace_header() const override { return devices::kX86TraceHeader; }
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

private:
  [[nodiscard]] std::uint32_t segment_base(int index) const {
    if constexpr (requires(const Cpu& cpu) { cpu.segment(0).base; }) {
      return cpu_.segment(index).base;
    } else {
      return static_cast<std::uint32_t>(cpu_.segments[static_cast<std::size_t>(index)]) << 4;
    }
  }
  [[nodiscard]] std::uint32_t code_base() const { return segment_base(Cpu::kCs); }
  [[nodiscard]] std::function<std::uint8_t(std::uint32_t)> code_reader() const {
    return [this, base = code_base()](std::uint32_t offset) { return peek_(base + offset); };
  }
  void update_watching() {
    watching_ = static_cast<bool>(trace_sink_) || static_cast<bool>(exec_hook_) || static_cast<bool>(step_hook_);
  }

  Cpu& cpu_;
  Peek peek_;
  devices::X86Isa isa_;
  std::string name_;
  std::function<void(const emu::TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  bool watching_ = false;
};

} // namespace vitrine::cores
