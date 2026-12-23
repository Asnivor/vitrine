// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/k1801vm1/pdp11_disassembler.h"
#include "emu/services.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// The debugger's services (registers, disassembly, tracing and the execution hooks) over a machine's PDP-11 processor
// (K1801Vm1 or K1801Vm2). The machine owns one, hands it out from query_service(), and reports its instructions, data
// accesses and writes to device registers. Everything it shows is in octal, as the machines' own documents have it.
template <class Cpu>
class Pdp11Debug final : public emu::Debuggable, public emu::Disassembler, public emu::Tracer, public emu::ExecHooks {
public:
  using Peek = std::function<std::uint8_t(std::uint16_t)>;

  Pdp11Debug(Cpu& cpu, std::string cpu_name, Peek peek)
      : cpu_(cpu), cpu_name_(std::move(cpu_name)), peek_(std::move(peek)) {}

  // ---- what the machine reports ----
  void instruction(std::uint16_t pc) {
    if (!watching_) {
      return;
    }
    if (trace_sink_) {
      trace(pc);
    }
    if (exec_hook_) {
      exec_hook_(pc);
    }
    if (step_hook_) {
      step_hook_({pc, cpu_.register_value(Cpu::kStackPointer), interrupted_});
    }
    interrupted_ = false;
  }
  // The next instruction is the first of an interrupt's routine.
  void interrupt() { interrupted_ = true; }
  void ram_access(std::uint16_t address, bool write) {
    if (ram_access_hook_) {
      ram_access_hook_(address, write);
    }
  }
  void port_write(std::uint16_t address, std::uint8_t value) {
    if (port_write_hook_) {
      port_write_hook_(address, value);
    }
  }

  // ---- emu::Debuggable ----
  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    std::vector<emu::RegisterValue> list;
    for (int number = 0; number < kGeneralRegisters; ++number) {
      list.push_back({"R" + std::to_string(number), cpu_.register_value(number), 16});
    }
    list.push_back({"SP", cpu_.register_value(Cpu::kStackPointer), 16});
    list.push_back({"PC", cpu_.instruction_address(), 16});
    list.push_back({"PSW", cpu_.psw(), 16});
    return list;
  }

  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto word = static_cast<std::uint16_t>(value & 0xFFFF);
    if (name == "SP") {
      cpu_.set_register(Cpu::kStackPointer, word);
    } else if (name == "PC") {
      const auto even = static_cast<std::uint16_t>(word & 0xFFFE);
      cpu_.continue_at(even,
                       static_cast<std::uint16_t>(peek_(even) | (peek_(static_cast<std::uint16_t>(even + 1)) << 8)));
    } else if (name == "PSW") {
      cpu_.set_psw(word);
    } else if (name.size() == 2 && name[0] == 'R' && name[1] >= '0' && name[1] < '0' + kGeneralRegisters) {
      cpu_.set_register(name[1] - '0', word);
    } else {
      return false;
    }
    return true;
  }

  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(cpu_.time() / 2); }

  // ---- emu::Disassembler ----
  [[nodiscard]] std::string cpu_name() const override { return cpu_name_; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    auto instruction = devices::disassemble_pdp11(static_cast<std::uint16_t>(address & 0xFFFE), peek_, kCodes);
    return {std::move(instruction.text), instruction.length};
  }

  // ---- emu::Tracer ----
  [[nodiscard]] std::string trace_header() const override {
    return cpu_name_ + " PC, words, instruction; R0 to R5, SP, PSW (octal) and clocks";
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
  static constexpr int kGeneralRegisters = 6;
  static constexpr devices::Pdp11Codes kCodes = Cpu::kCodes;

  static std::string octal(std::uint16_t value) {
    constexpr std::size_t kDigits = 6;
    std::string out(kDigits, '0');
    for (std::size_t index = kDigits; index-- > 0;) {
      out[index] = static_cast<char>('0' + (value & 7));
      value = static_cast<std::uint16_t>(value >> 3);
    }
    return out;
  }

  void update_watching() {
    watching_ = static_cast<bool>(trace_sink_) || static_cast<bool>(exec_hook_) || static_cast<bool>(step_hook_);
  }

  void trace(std::uint16_t pc) {
    if (interrupted_) {
      trace_sink_({"====IRQ====", {}});
    }
    constexpr std::size_t kTextColumn = 30;
    const auto instruction = devices::disassemble_pdp11(pc, peek_, kCodes);
    std::string line = octal(pc) + " ";
    for (int index = 0; index < instruction.length; index += 2) {
      const auto address = static_cast<std::uint16_t>(pc + index);
      line += " " +
              octal(static_cast<std::uint16_t>(peek_(address) | (peek_(static_cast<std::uint16_t>(address + 1)) << 8)));
    }
    line.resize(kTextColumn, ' ');
    line += instruction.text;
    std::string values;
    for (int number = 0; number < kGeneralRegisters; ++number) {
      values += "R" + std::to_string(number) + "=" + octal(cpu_.register_value(number)) + " ";
    }
    values += "SP=" + octal(cpu_.register_value(Cpu::kStackPointer)) + " PSW=" + octal(cpu_.psw()) +
              " CY=" + std::to_string(total_cycles());
    trace_sink_({std::move(line), std::move(values)});
  }

  Cpu& cpu_;
  std::string cpu_name_;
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
