// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/i8080/i8080_disassembler.h"
#include "emu/services.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// The debugger's services (registers, disassembly, tracing and the execution hooks) over a machine's one 8080 or 8085. The
// machine owns one, hands it out from query_service(), and reports its instructions, data accesses and port writes.
template <class Cpu>
class I8080Debug final : public emu::Debuggable, public emu::Disassembler, public emu::Tracer, public emu::ExecHooks {
public:
  using Peek = std::function<std::uint8_t(std::uint16_t)>;

  I8080Debug(Cpu& cpu, Peek peek) : cpu_(cpu), peek_(std::move(peek)) {}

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
      step_hook_({pc, cpu_.SP, interrupt});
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
    return {{"A", cpu_.A, 8},      {"F", cpu_.psw(), 8}, {"BC", cpu_.bc(), 16}, {"DE", cpu_.de(), 16},
            {"HL", cpu_.hl(), 16}, {"SP", cpu_.SP, 16},  {"PC", cpu_.PC, 16},   {"INTE", cpu_.IFF ? 1u : 0u, 1}};
  }

  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto word = static_cast<std::uint16_t>(value & 0xFFFF);
    const auto byte = static_cast<std::uint8_t>(value & 0xFF);
    if (name == "A") {
      cpu_.A = byte;
    } else if (name == "F") {
      cpu_.SF = (byte & 0x80) != 0;
      cpu_.ZF = (byte & 0x40) != 0;
      cpu_.HF = (byte & 0x10) != 0;
      cpu_.PF = (byte & 0x04) != 0;
      cpu_.CF = (byte & 0x01) != 0;
      if constexpr (kIs8085) {
        cpu_.KF = (byte & 0x20) != 0;
        cpu_.VF = (byte & 0x02) != 0;
      }
    } else if (name == "BC") {
      cpu_.set_bc(word);
    } else if (name == "DE") {
      cpu_.set_de(word);
    } else if (name == "HL") {
      cpu_.set_hl(word);
    } else if (name == "SP") {
      cpu_.SP = word;
    } else if (name == "PC") {
      cpu_.PC = word;
    } else {
      return false;
    }
    return true;
  }

  [[nodiscard]] std::uint64_t total_cycles() const override { return cpu_.cycles; }

  // ---- emu::Disassembler ----
  [[nodiscard]] std::string cpu_name() const override { return kIs8085 ? "8085" : "8080"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    auto instruction = instruction_at(static_cast<std::uint16_t>(address));
    return {std::move(instruction.text), instruction.length};
  }

  // ---- emu::Tracer ----
  [[nodiscard]] std::string trace_header() const override {
    return cpu_name() + " PC, opcode bytes, instruction; A F BC DE HL SP PC CY";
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
  static constexpr bool kIs8085 = requires(Cpu& cpu) { cpu.KF; };

  [[nodiscard]] devices::I8080Disassembly instruction_at(std::uint16_t address) const {
    return kIs8085 ? devices::disassemble_i8085(address, peek_) : devices::disassemble_i8080(address, peek_);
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

  void update_watching() {
    watching_ = static_cast<bool>(trace_sink_) || static_cast<bool>(exec_hook_) || static_cast<bool>(step_hook_);
  }

  void trace(std::uint16_t pc, bool interrupt) {
    if (interrupt) {
      trace_sink_({"====IRQ====", {}});
    }
    constexpr std::size_t kTextColumn = 16;
    const auto instruction = instruction_at(pc);
    std::string line = hex(pc, 4) + " ";
    for (int index = 0; index < instruction.length; ++index) {
      line += " " + hex(peek_(static_cast<std::uint16_t>(pc + index)), 2);
    }
    line.resize(kTextColumn, ' ');
    line += instruction.text;
    trace_sink_({line, "A=" + hex(cpu_.A, 2) + " F=" + hex(cpu_.psw(), 2) + " BC=" + hex(cpu_.bc(), 4) +
                           " DE=" + hex(cpu_.de(), 4) + " HL=" + hex(cpu_.hl(), 4) + " SP=" + hex(cpu_.SP, 4) +
                           " PC=" + hex(pc, 4) + " CY=" + std::to_string(cpu_.cycles)});
  }

  Cpu& cpu_;
  Peek peek_;
  std::function<void(const emu::TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool watching_ = false;
};

} // namespace vitrine::cores
