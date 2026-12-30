// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cpu_debug.h"
#include "devices/cpu/arm/arm32.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// The debugger's services over a machine's one 32-bit ARM (devices::Arm32), without its memory management. The
// processor reports its own instructions, and only while somebody listens.
template <class Cpu>
class Arm32Debug final : public CpuDebug {
public:
  using PeekWord = std::function<std::uint32_t(std::uint32_t)>;

  Arm32Debug(Cpu& cpu, std::string name, PeekWord peek) : cpu_(cpu), name_(std::move(name)), peek_(std::move(peek)) {}

  // ---- emu::Debuggable ----
  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    std::vector<emu::RegisterValue> values;
    for (unsigned i = 0; i < kPc; ++i)
      values.push_back({"R" + std::to_string(i), cpu_.reg(i), 32});
    values.push_back({"PC", cpu_.pc(), 32});
    values.push_back({"CPSR", cpu_.cpsr(), 32});
    values.push_back({"SPSR", cpu_.spsr(), 32});
    return values;
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto word = static_cast<std::uint32_t>(value & 0xFFFFFFFF);
    if (name == "CPSR") {
      cpu_.set_cpsr(word);
      return true;
    }
    for (unsigned i = 0; i <= kPc; ++i) {
      if (name == (i == kPc ? "PC" : "R" + std::to_string(i))) {
        cpu_.set_register(i, word);
        return true;
      }
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(cpu_.time()); }

  // ---- emu::Disassembler ----
  [[nodiscard]] std::string cpu_name() const override { return name_; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    const auto at = static_cast<std::uint32_t>(address & 0xFFFFFFFC);
    return {devices::arm32_disassemble(at, peek_(at)), 4};
  }

  [[nodiscard]] std::string trace_header() const override { return "PC, opcode, instruction; the registers, CY"; }

  // ---- the hooks: the processor's own go in with the first ----
  void set_trace_sink(std::function<void(const emu::TraceLine&)> sink) override {
    traces_ = static_cast<bool>(sink);
    CpuDebug::set_trace_sink(std::move(sink));
    listen();
  }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override {
    executes_ = static_cast<bool>(hook);
    CpuDebug::set_exec_hook(std::move(hook));
    listen();
  }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    steps_ = static_cast<bool>(hook);
    CpuDebug::set_step_hook(std::move(hook));
    listen();
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    if (hook) {
      cpu_.set_access_hook([hook = std::move(hook)](std::uint32_t address, bool write) { hook(address, write); });
    } else {
      cpu_.set_access_hook({});
    }
    return true;
  }
  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> /*hook*/) override { return false; }

private:
  static constexpr unsigned kPc = 15;

  void listen() {
    if (!traces_ && !executes_ && !steps_) {
      cpu_.set_step_hook({});
      return;
    }
    cpu_.set_step_hook([this](std::int64_t address) {
      if (address < 0) { // an interrupt is taken
        interrupt_ = true;
        return;
      }
      instruction(static_cast<std::uint32_t>(address), std::exchange(interrupt_, false));
    });
  }

  [[nodiscard]] std::uint32_t stack_pointer() const override { return cpu_.reg(13); }
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override {
    const std::uint32_t word = peek_(pc);
    return hex(pc, 8) + "  " + hex(word, 8) + "  " + devices::arm32_disassemble(pc, word);
  }
  [[nodiscard]] std::string trace_registers() const override {
    std::string line;
    for (unsigned i = 0; i < kPc; ++i)
      line += "R" + std::to_string(i) + "=" + hex(cpu_.reg(i), 8) + " ";
    return line + "CPSR=" + hex(cpu_.cpsr(), 8);
  }

  Cpu& cpu_;
  std::string name_;
  PeekWord peek_;
  bool traces_ = false;
  bool executes_ = false;
  bool steps_ = false;
  bool interrupt_ = false;
};

} // namespace vitrine::cores
