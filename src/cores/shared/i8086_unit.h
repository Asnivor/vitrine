// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/i8086/i8086.h"
#include "devices/cpu/x86/x86_trace.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// An 8086 (kWordBus) or 8088 and the debugger's services over it. Time is the CPU's clock since the machine was made.
// Board is the machine around it, called directly:
//
//   std::uint16_t read_memory(std::uint32_t address, bool word);
//   void write_memory(std::uint32_t address, std::uint16_t value, bool word);
//   std::uint8_t peek(std::uint32_t address) const;             // for a debugger, without side effects
//   void poke(std::uint32_t address, std::uint8_t value);
//   std::uint16_t read_io(std::uint16_t port, bool word);
//   void write_io(std::uint16_t port, std::uint16_t value, bool word);
//   std::uint8_t acknowledge_interrupt();                       // both cycles; the second's value is the vector
//   int memory_wait(std::uint32_t address);                     // wait states
//   int io_wait(std::uint16_t port);                            // or io_wait(port, bool write)
//   void run_to(std::int64_t now);                              // brings the machine's devices up to a time
//   std::int64_t next_event() const;                            // when run_to() must be called next, at the latest
//
// and, where another chip can have the bus (Intel's RQ/GT or HOLD), a clock of it; true asks for the bus:
//
//   bool clock_bus_master(bool granted);
//
// and, where a chip holds READY for as long as it needs, after the wait states; it must not be for ever:
//
//   bool bus_ready();
//
// run_to() is called before a port is used, so a device sees the time of each access. The board drives cpu()'s lines.
template <class Board, bool kWordBus = true>
class I8086Unit final : public emu::Debuggable, public emu::Disassembler, public emu::Tracer, public emu::ExecHooks {
public:
  using Cpu = devices::I808x<I8086Unit, kWordBus>;
  using BusCycle = devices::x86::BusCycle;

  explicit I8086Unit(Board& board) : board_(board), cpu_(*this), bus_(*this) {}

  [[nodiscard]] Cpu& cpu() { return cpu_; }
  [[nodiscard]] emu::MemoryDomain& bus_domain() { return bus_; }
  [[nodiscard]] std::int64_t now() const { return now_; }
  // The LOCK pin, which some boards decode with an address.
  [[nodiscard]] bool locked() const { return locked_; }

  void reset() {
    waits_ = 0;
    locked_ = false;
    cpu_.reset();
    settle();
  }

  void run(std::int64_t until) {
    settle();
    while (now_ < until) {
      cpu_.step();
    }
  }
  // The board has changed something that moves its next event.
  void settle() { next_event_ = static_cast<const Board&>(board_).next_event(); }

  void sync_state(emu::StateArchive& archive) {
    archive.section(kWordBus ? "8086" : "8088", 1, [&] {
      archive.sync("now", now_);
      archive.sync("waits", waits_);
      archive.sync("locked", locked_);
      cpu_.sync_state(archive);
      if (archive.is_reading()) {
        settle();
      }
    });
  }

  // ---- the CPU's bus ----
  void bus_start(BusCycle kind, std::uint32_t address, bool /*word*/) {
    switch (kind) {
    case BusCycle::kIoRead:
    case BusCycle::kIoWrite:
      if constexpr (requires { board_.io_wait(std::uint16_t{}, true); }) {
        waits_ = board_.io_wait(static_cast<std::uint16_t>(address), kind == BusCycle::kIoWrite);
      } else {
        waits_ = board_.io_wait(static_cast<std::uint16_t>(address));
      }
      break;
    case BusCycle::kInterruptAcknowledge: waits_ = 0; break;
    default: waits_ = board_.memory_wait(address); break;
    }
  }
  bool ready() {
    if (waits_ > 0) {
      --waits_;
      return false;
    }
    if constexpr (requires { board_.bus_ready(); }) {
      return board_.bus_ready();
    } else {
      return true;
    }
  }
  std::uint16_t bus_read(BusCycle kind, std::uint32_t address, bool word) {
    switch (kind) {
    case BusCycle::kIoRead: {
      board_.run_to(now_);
      const std::uint16_t value = board_.read_io(static_cast<std::uint16_t>(address), word);
      settle();
      return value;
    }
    case BusCycle::kInterruptAcknowledge: {
      board_.run_to(now_);
      const std::uint8_t vector = board_.acknowledge_interrupt();
      settle();
      return vector;
    }
    default:
      if (ram_access_ && kind == BusCycle::kMemoryRead) [[unlikely]] {
        ram_access_(address, false);
      }
      return board_.read_memory(address, word);
    }
  }
  void bus_write(BusCycle kind, std::uint32_t address, std::uint16_t value, bool word) {
    if (kind == BusCycle::kIoWrite) {
      if (port_write_) [[unlikely]] {
        port_write_(address, static_cast<std::uint8_t>(value & 0xFF));
        if (word) {
          port_write_(address + 1, static_cast<std::uint8_t>(value >> 8));
        }
      }
      board_.run_to(now_);
      board_.write_io(static_cast<std::uint16_t>(address), value, word);
      settle();
      return;
    }
    if (ram_access_) [[unlikely]] {
      ram_access_(address, true);
    }
    board_.write_memory(address, value, word);
  }
  void tick() {
    ++now_;
    if (now_ >= next_event_) {
      board_.run_to(now_);
      settle();
    }
    if constexpr (requires { board_.clock_bus_master(true); }) {
      cpu_.set_hold(board_.clock_bus_master(cpu_.hlda()));
    }
  }
  void lock(bool active) { locked_ = active; }
  void instruction_start(std::uint16_t segment, std::uint16_t offset, bool interrupt) {
    if (watching_) [[unlikely]] {
      watch((static_cast<std::uint32_t>(segment) << 4) + offset, interrupt);
    }
  }

  // ---- emu::Debuggable, Disassembler and Tracer ----
  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override { return devices::x86_registers(cpu_); }
  bool set_register(std::string_view name, std::uint64_t value) override {
    return devices::set_x86_register(cpu_, name, value);
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return cpu_.cycles(); }
  [[nodiscard]] std::string cpu_name() const override { return kWordBus ? "8086" : "8088"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    // An address in the present code segment is shown with its offset there.
    const std::uint32_t base = static_cast<std::uint32_t>(cpu_.segments[Cpu::kCs]) << 4;
    const std::uint32_t offset = static_cast<std::uint32_t>(address) - base;
    const bool inside = offset < 0x10000;
    const std::uint32_t start = inside ? base : static_cast<std::uint32_t>(address) & 0xF0000;
    const auto line = devices::disassemble_as_cpu(
        cpu_, inside ? offset : static_cast<std::uint32_t>(address) & 0xFFFF,
        [&](std::uint32_t at) { return peek_linear(start + (at & 0xFFFF)); }, kIsa);
    return {line.text, line.length};
  }
  [[nodiscard]] std::string trace_header() const override { return devices::kX86TraceHeader; }
  void set_trace_sink(std::function<void(const emu::TraceLine&)> sink) override {
    trace_ = std::move(sink);
    update_watching();
  }

  // ---- emu::ExecHooks ----
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override {
    exec_ = std::move(hook);
    update_watching();
  }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_ = std::move(hook);
    update_watching();
    return true;
  }
  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) override {
    port_write_ = std::move(hook);
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_access_ = std::move(hook);
    return true;
  }

private:
  static constexpr devices::X86Isa kIsa = devices::X86Isa::k8086;
  static constexpr std::uint32_t kAddressMask = 0xFFFFF;

  // The CPU's megabyte.
  class Bus final : public emu::MemoryDomain {
  public:
    explicit Bus(I8086Unit& unit) : unit_(unit) {}
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return kAddressMask + 1; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return unit_.peek_linear(static_cast<std::uint32_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      unit_.board_.poke(static_cast<std::uint32_t>(address) & kAddressMask, value);
    }

  private:
    I8086Unit& unit_;
  };

  [[nodiscard]] std::uint8_t peek_linear(std::uint32_t address) const {
    return static_cast<const Board&>(board_).peek(address & kAddressMask);
  }

  void update_watching() {
    watching_ = static_cast<bool>(trace_) || static_cast<bool>(exec_) || static_cast<bool>(step_);
  }
  void watch(std::uint32_t address, bool interrupt) {
    if (trace_) {
      if (interrupt) {
        trace_({"====IRQ====", {}});
      }
      const std::uint32_t base = static_cast<std::uint32_t>(cpu_.segments[Cpu::kCs]) << 4;
      const auto read = [&](std::uint32_t at) { return peek_linear(base + (at & 0xFFFF)); };
      trace_({devices::x86_trace_disassembly(cpu_, read, kIsa), devices::x86_trace_registers(cpu_)});
    }
    if (exec_) {
      exec_(address & kAddressMask);
    }
    if (step_) {
      const std::uint32_t stack =
          (static_cast<std::uint32_t>(cpu_.segments[Cpu::kSs]) << 4) + cpu_.regs[Cpu::kSp];
      step_({address & kAddressMask, stack & kAddressMask, interrupt});
    }
  }

  Board& board_;
  std::function<void(const emu::TraceLine&)> trace_;
  std::function<void(std::uint64_t)> exec_;
  std::function<void(const Step&)> step_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_;
  std::function<void(std::uint64_t, bool)> ram_access_;
  bool watching_ = false;
  bool locked_ = false;
  int waits_ = 0;
  std::int64_t now_ = 0;
  std::int64_t next_event_ = 0;
  Cpu cpu_;
  Bus bus_;
};

} // namespace vitrine::cores
