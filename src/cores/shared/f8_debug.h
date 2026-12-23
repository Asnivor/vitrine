// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/f8/f8_disassembler.h"
#include "emu/services.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// The debugger's services (registers, disassembly, tracing and the execution hooks) over a machine's one F8
// (devices::F8). The machine owns one, offers it, and reports its instructions and data accesses. An F8 has no stack:
// the hooks get its pointer into the scratchpad, ISAR, in the stack pointer's place.
template <class Cpu>
class F8Debug final : public emu::Debuggable, public emu::Disassembler, public emu::Tracer, public emu::ExecHooks {
public:
  using Peek = std::function<std::uint8_t(std::uint16_t)>;

  // `clocks`: the machine's count of the CPU's clocks.
  F8Debug(Cpu& cpu, Peek peek, const std::int64_t& clocks) : cpu_(cpu), peek_(std::move(peek)), clocks_(clocks) {}

  // ---- what the machine reports ----
  // Before each instruction; `interrupt`: it is the first of an interrupt's routine.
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
      step_hook_({pc, cpu_.ISAR, interrupt});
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
    return {{"A", cpu_.A, 8},      {"W", cpu_.W, 5},      {"IS", cpu_.ISAR, 6},  {"PC0", cpu_.pc(), 16},
            {"PC1", cpu_.PC1, 16}, {"DC0", cpu_.DC0, 16}, {"DC1", cpu_.DC1, 16}};
  }

  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto word = static_cast<std::uint16_t>(value & 0xFFFF);
    const auto byte = static_cast<std::uint8_t>(value & 0xFF);
    if (name == "A") {
      cpu_.A = byte;
    } else if (name == "W") {
      cpu_.W = static_cast<std::uint8_t>(byte & 0x1F);
    } else if (name == "IS") {
      cpu_.ISAR = static_cast<std::uint8_t>(byte & 0x3F);
    } else if (name == "PC0") {
      cpu_.set_pc(word);
    } else if (name == "PC1") {
      cpu_.PC1 = word;
    } else if (name == "DC0") {
      cpu_.DC0 = word;
    } else if (name == "DC1") {
      cpu_.DC1 = word;
    } else {
      return false;
    }
    return true;
  }

  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(clocks_); }

  // ---- emu::Disassembler ----
  [[nodiscard]] std::string cpu_name() const override { return "F8"; }
  [[nodiscard]] std::string pc_register() const override { return "PC0"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    const auto at = static_cast<std::uint16_t>(address);
    auto instruction = devices::disassemble_f8(at, peek_);
    return {std::move(instruction.text), instruction.length};
  }

  // ---- emu::Tracer ----
  [[nodiscard]] std::string trace_header() const override {
    return "F8 PC0, opcode bytes, instruction; A W IS PC1 DC0 DC1 CY";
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
    trace_sink_({line, "A=" + hex(cpu_.A, 2) + " W=" + hex(cpu_.W, 2) + " IS=" + hex(cpu_.ISAR, 2) +
                           " PC1=" + hex(cpu_.PC1, 4) + " DC0=" + hex(cpu_.DC0, 4) + " DC1=" + hex(cpu_.DC1, 4) +
                           " CY=" + std::to_string(clocks_)});
  }

  Cpu& cpu_;
  Peek peek_;
  const std::int64_t& clocks_;
  std::function<void(const emu::TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool watching_ = false;
};

} // namespace vitrine::cores
