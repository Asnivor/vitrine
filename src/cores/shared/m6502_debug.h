// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/m6502/m6502.h"
#include "devices/cpu/m6502/m6502_disassembler.h"
#include "emu/services.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// The debugger's services (registers, disassembly, tracing and the execution hooks) over a machine's one 6502.
// The machine owns one, hands it out from query_service(), clocks its CPU through tick(), and reports its data accesses
// and port writes.
template <class Cpu>
class M6502Debug final : public emu::Debuggable, public emu::Disassembler, public emu::Tracer, public emu::ExecHooks {
public:
  using Peek = std::function<std::uint8_t(std::uint16_t)>;

  M6502Debug(Cpu& cpu, Peek peek, devices::M6502Variant variant = devices::M6502Variant::Nmos6502)
      : cpu_(cpu), peek_(std::move(peek)), variant_(variant) {}

  // ---- what the machine calls ----
  // One clock of the CPU, telling whoever watches of the instruction it begins.
  void tick() {
    decode();
    cpu_.access();
  }
  // Its first half alone, for a machine that holds the CPU before the access: it calls the CPU's access() itself.
  void decode() {
    if (!watching_ || !cpu_.sync() || cpu_.rdy_pin()) { // held, it only fetches again
      cpu_.decode();
      return;
    }
    const std::uint16_t pc = cpu_.address();
    cpu_.decode();
    if (cpu_.interrupting()) {
      interrupt_ = true; // the one fetched isn't run: the handler's first is next
    } else {
      instruction(pc, interrupt_);
      interrupt_ = false;
    }
  }
  void ram_access(std::uint16_t address, bool write) {
    if (ram_access_hook_ && !cpu_.sync()) {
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
    return {{"A", cpu_.A, 8}, {"X", cpu_.X, 8}, {"Y", cpu_.Y, 8},
            {"S", cpu_.S, 8}, {"P", cpu_.P, 8}, {"PC", cpu_.PC, 16}};
  }

  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto byte = static_cast<std::uint8_t>(value & 0xFF);
    if (name == "A") {
      cpu_.A = byte;
    } else if (name == "X") {
      cpu_.X = byte;
    } else if (name == "Y") {
      cpu_.Y = byte;
    } else if (name == "S") {
      cpu_.S = byte;
    } else if (name == "P") {
      cpu_.P = byte;
    } else if (name == "PC") {
      const auto pc = static_cast<std::uint16_t>(value & 0xFFFF);
      cpu_.jump(pc, peek_(pc));
    } else {
      return false;
    }
    return true;
  }

  [[nodiscard]] std::uint64_t total_cycles() const override { return cpu_.cycles; }

  // ---- emu::Disassembler ----
  [[nodiscard]] std::string cpu_name() const override { return cpu_.cmos() ? "65C02" : "6502"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    auto instruction = decode(static_cast<std::uint16_t>(address & 0xFFFF));
    return {std::move(instruction.text), instruction.length};
  }

  // ---- emu::Tracer ----
  [[nodiscard]] std::string trace_header() const override { return "6502 PC, opcode bytes, instruction; A X Y S P CY"; }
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
  static constexpr std::uint32_t kStackPage = 0x100;

  [[nodiscard]] devices::M6502Disassembly decode(std::uint16_t address) const {
    return devices::disassemble_m6502(address, peek_, variant_);
  }

  void update_watching() {
    watching_ = static_cast<bool>(trace_sink_) || static_cast<bool>(exec_hook_) || static_cast<bool>(step_hook_);
  }

  void instruction(std::uint16_t pc, bool interrupt) {
    if (trace_sink_) {
      trace(pc, interrupt);
    }
    if (exec_hook_) {
      exec_hook_(pc);
    }
    if (step_hook_) {
      step_hook_({pc, kStackPage + cpu_.S, interrupt});
    }
  }

  static std::string hex(std::uint32_t value, int digits) {
    static constexpr char kDigits[] = "0123456789ABCDEF";
    std::string out(static_cast<std::size_t>(digits), '0');
    for (int index = digits - 1; index >= 0; --index) {
      out[static_cast<std::size_t>(index)] = kDigits[value & 0xF];
      value >>= 4;
    }
    return out;
  }

  void trace(std::uint16_t pc, bool interrupt) {
    if (interrupt) {
      trace_sink_({"====IRQ====", {}});
    }
    constexpr std::size_t kTextColumn = 16;
    const auto instruction = decode(pc);
    std::string line = hex(pc, 4) + " ";
    for (int index = 0; index < instruction.length; ++index) {
      line += " " + hex(peek_(static_cast<std::uint16_t>(pc + index)), 2);
    }
    line.resize(kTextColumn, ' ');
    line += instruction.text;
    trace_sink_({line, "A=" + hex(cpu_.A, 2) + " X=" + hex(cpu_.X, 2) + " Y=" + hex(cpu_.Y, 2) +
                           " S=" + hex(cpu_.S, 2) + " P=" + hex(cpu_.P, 2) + " CY=" + std::to_string(cpu_.cycles)});
  }

  Cpu& cpu_;
  Peek peek_;
  devices::M6502Variant variant_;
  std::function<void(const emu::TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool watching_ = false;
  bool interrupt_ = false;
};

} // namespace vitrine::cores
