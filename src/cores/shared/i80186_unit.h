// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/i80186/i80186.h"
#include "devices/cpu/x86/x86_trace.h"
#include "devices/io/i80186_peripherals/i80186_peripherals.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// An 80186: the CPU, the peripherals on its chip, and the debugger's services over them. Time is the CPU's clock since
// the machine was made. Board is the machine around it, called directly:
//
//   devices::X86Page page(std::uint32_t address);               // ordinary memory: 4K at a time
//   std::uint8_t read_memory(std::uint32_t address);            // what page() doesn't give
//   void write_memory(std::uint32_t address, std::uint8_t value);
//   std::uint8_t peek(std::uint32_t address) const;             // for a debugger, without side effects
//   void poke(std::uint32_t address, std::uint8_t value);
//   std::uint16_t read_io(std::uint16_t port, std::uint16_t mask);   // an even port; mask says which half is used
//   void write_io(std::uint16_t port, std::uint16_t value, std::uint16_t mask);
//   std::uint8_t cascade_vector(int pin);                       // from the interrupt controller on INT0 or INT1
//   void run_to(std::int64_t now);                              // brings the machine's devices up to a time
//   std::int64_t next_event() const;                            // when run_to() must be called next, at the latest
//   int hold_bus(std::int64_t now);                             // optional: another chip has the bus for so many clocks,
//                                                               // unless a DMA transfer waits; asked until it says 0
//
// run_to() is always called before a port is used, so a device sees the time of each access. The board tells the
// peripherals what its lines do (peripherals().set_interrupt_pin() and set_dma_request()) whenever it runs.
template <class Board>
class I80186Unit final : public emu::Debuggable, public emu::Disassembler, public emu::Tracer, public emu::ExecHooks {
public:
  using Cpu = devices::I80186<I80186Unit>;

  explicit I80186Unit(Board& board) : board_(board), cpu_(*this), bus_(*this) {}

  [[nodiscard]] Cpu& cpu() { return cpu_; }
  [[nodiscard]] devices::I80186Peripherals& peripherals() { return peripherals_; }
  [[nodiscard]] emu::MemoryDomain& bus_domain() { return bus_; }
  [[nodiscard]] std::int64_t now() const { return static_cast<std::int64_t>(cpu_.cycles()); }
  // An 8087 beside it, or null.
  void set_coprocessor(devices::X87* coprocessor) { coprocessor_ = coprocessor; }

  // The RES pin.
  void reset() {
    peripherals_.reset(now());
    cpu_.reset();
    settle();
  }

  void run(std::int64_t until) {
    settle();
    while (now() < until) {
      if (now() >= next_event_) {
        catch_up();
        settle();
      }
      while (peripherals_.dma_due() && now() < until) {
        peripherals_.advance_to(now());
        cpu_.stall(peripherals_.transfer(*this));
        catch_up();
        settle();
      }
      if constexpr (requires { board_.hold_bus(now()); }) {
        if (const int held = board_.hold_bus(now()); held > 0) {
          cpu_.stall(held);
          continue;
        }
      }
      cpu_.step();
      if (cpu_.halted() && !peripherals_.interrupt_request() && !peripherals_.dma_due()) {
        cpu_.skip_to(static_cast<std::uint64_t>(std::max(std::min(until, next_event_), now())));
      }
    }
    catch_up(); // so that a state taken now has the lines as they are, not as they were at the last event
    settle();
  }

  // The machine has put other memory at some addresses.
  void refresh_pages() { cpu_.refresh_pages(); }

  // After the board's own, which says where the memory is.
  void sync_state(emu::StateArchive& archive) {
    archive.section("80186", 1, [&] {
      peripherals_.sync_state(archive);
      cpu_.sync_state(archive);
      if (archive.is_reading()) {
        settle();
      }
    });
  }

  // ---- the CPU's bus ----
  devices::X86Page page(std::uint32_t address) {
    devices::X86Page memory = board_.page(address);
    if (ram_access_ && memory.write != nullptr) {
      memory.read = nullptr;
      memory.write = nullptr;
    }
    return memory;
  }
  std::uint8_t read8(std::uint32_t address) {
    if (ram_access_) [[unlikely]] {
      ram_access_(address, false);
    }
    return read_byte(address);
  }
  std::uint16_t read16(std::uint32_t address) {
    const int low = read8(address);
    return static_cast<std::uint16_t>(low | read_byte(address + 1) << 8);
  }
  void write8(std::uint32_t address, std::uint8_t value) {
    if (ram_access_) [[unlikely]] {
      ram_access_(address, true);
    }
    write_byte(address, value);
  }
  void write16(std::uint32_t address, std::uint16_t value) {
    write8(address, static_cast<std::uint8_t>(value));
    write_byte(address + 1, static_cast<std::uint8_t>(value >> 8));
  }
  std::uint8_t in8(std::uint16_t port) {
    const bool high = (port & 1) != 0;
    const std::uint16_t value = read_port(port & 0xFFFE, high ? 0xFF00 : 0x00FF);
    return static_cast<std::uint8_t>(high ? value >> 8 : value);
  }
  std::uint16_t in16(std::uint16_t port) {
    if ((port & 1) != 0) {
      const int low = in8(port);
      return static_cast<std::uint16_t>(low | in8(static_cast<std::uint16_t>(port + 1)) << 8);
    }
    return read_port(port, 0xFFFF);
  }
  void out8(std::uint16_t port, std::uint8_t value) {
    if (port_write_) [[unlikely]] {
      port_write_(port, value);
    }
    if (peripherals_.answers(port)) {
      // Its registers take the whole bus, on which the CPU puts all of AX.
      write_port(port & 0xFFFE, static_cast<std::uint16_t>(cpu_.regs[Cpu::kAx]), 0xFFFF);
      return;
    }
    const bool high = (port & 1) != 0;
    write_port(port & 0xFFFE, static_cast<std::uint16_t>(high ? value << 8 : value), high ? 0xFF00 : 0x00FF);
  }
  void out16(std::uint16_t port, std::uint16_t value) {
    if ((port & 1) != 0) {
      out8(port, static_cast<std::uint8_t>(value));
      out8(static_cast<std::uint16_t>(port + 1), static_cast<std::uint8_t>(value >> 8));
      return;
    }
    if (port_write_) [[unlikely]] {
      port_write_(port, static_cast<std::uint8_t>(value));
      port_write_(static_cast<std::uint64_t>(port) + 1, static_cast<std::uint8_t>(value >> 8));
    }
    write_port(port, value, 0xFFFF);
  }
  std::uint8_t interrupt_acknowledge() {
    catch_up();
    const auto acknowledged = peripherals_.acknowledge();
    const std::uint8_t vector =
        acknowledged.cascade >= 0 ? board_.cascade_vector(acknowledged.cascade) : acknowledged.vector;
    settle();
    return vector;
  }
  void instruction_start(std::uint16_t segment, std::uint32_t offset, bool interrupt) {
    if (watching_) [[unlikely]] {
      watch((static_cast<std::uint32_t>(segment) << 4) + offset, interrupt);
    }
  }
  [[nodiscard]] devices::X87* coprocessor() { return coprocessor_; }

  // ---- the DMA's bus ----
  std::uint16_t dma_read(bool memory, std::uint32_t address, bool word) {
    if (memory) {
      const int low = read_byte(address);
      return static_cast<std::uint16_t>(word ? low | read_byte(address + 1) << 8 : low);
    }
    const auto port = static_cast<std::uint16_t>(address);
    return word ? in16(port) : in8(port);
  }
  void dma_write(bool memory, std::uint32_t address, std::uint16_t value, bool word) {
    if (memory) {
      write_byte(address, static_cast<std::uint8_t>(value));
      if (word) {
        write_byte(address + 1, static_cast<std::uint8_t>(value >> 8));
      }
      return;
    }
    const auto port = static_cast<std::uint16_t>(address);
    if (word) {
      out16(port, value);
    } else {
      out8(port, static_cast<std::uint8_t>(value));
    }
  }

  // ---- emu::Debuggable, Disassembler and Tracer ----
  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override { return devices::x86_registers(cpu_); }
  bool set_register(std::string_view name, std::uint64_t value) override {
    return devices::set_x86_register(cpu_, name, value);
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return cpu_.cycles(); }
  [[nodiscard]] std::string cpu_name() const override { return "80186"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    // An address in the present code segment is shown with its offset there.
    const std::uint32_t base = cpu_.segment(Cpu::kCs).base;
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
  // Instructions fetched from RAM are among the reads.
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_access_ = std::move(hook);
    cpu_.refresh_pages();
    return true;
  }

private:
  static constexpr devices::X86Isa kIsa = devices::X86Isa::k80186;
  static constexpr std::uint32_t kPageMask = 0xFFF;
  static constexpr std::uint32_t kAddressMask = 0xFFFFF;

  // The CPU's megabyte.
  class Bus final : public emu::MemoryDomain {
  public:
    explicit Bus(I80186Unit& unit) : unit_(unit) {}
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return kAddressMask + 1; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return unit_.peek_linear(static_cast<std::uint32_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      unit_.board_.poke(static_cast<std::uint32_t>(address) & kAddressMask, value);
    }

  private:
    I80186Unit& unit_;
  };

  [[nodiscard]] std::uint8_t peek_linear(std::uint32_t address) const {
    return static_cast<const Board&>(board_).peek(address & kAddressMask);
  }

  [[nodiscard]] std::uint8_t read_byte(std::uint32_t address) {
    address &= kAddressMask;
    const devices::X86Page memory = board_.page(address & ~kPageMask);
    return memory.read != nullptr ? memory.read[address & kPageMask] : board_.read_memory(address);
  }
  void write_byte(std::uint32_t address, std::uint8_t value) {
    address &= kAddressMask;
    const devices::X86Page memory = board_.page(address & ~kPageMask);
    if (memory.write != nullptr) {
      memory.write[address & kPageMask] = value;
    } else {
      board_.write_memory(address, value);
    }
  }

  [[nodiscard]] std::uint16_t read_port(int port, std::uint16_t mask) {
    catch_up();
    const auto address = static_cast<std::uint16_t>(port);
    const std::uint16_t value =
        peripherals_.answers(address) ? peripherals_.read(port & 0xFF) : board_.read_io(address, mask);
    settle();
    return value;
  }
  void write_port(int port, std::uint16_t value, std::uint16_t mask) {
    catch_up();
    const auto address = static_cast<std::uint16_t>(port);
    if (peripherals_.answers(address)) {
      peripherals_.write(port & 0xFF, value);
    } else {
      board_.write_io(address, value, mask);
    }
    settle();
  }

  void catch_up() {
    peripherals_.advance_to(now());
    board_.run_to(now());
  }
  // Something has changed: the CPU's interrupt line and the next event with it.
  void settle() {
    cpu_.set_intr(peripherals_.interrupt_request());
    next_event_ = std::min(peripherals_.next_event(), static_cast<const Board&>(board_).next_event());
  }

  void update_watching() {
    watching_ = static_cast<bool>(trace_) || static_cast<bool>(exec_) || static_cast<bool>(step_);
  }
  void watch(std::uint32_t address, bool interrupt) {
    if (trace_) {
      if (interrupt) {
        trace_({"====IRQ====", {}});
      }
      const std::uint32_t base = cpu_.segment(Cpu::kCs).base;
      const auto read = [&](std::uint32_t at) { return peek_linear(base + (at & 0xFFFF)); };
      trace_({devices::x86_trace_disassembly(cpu_, read, kIsa), devices::x86_trace_registers(cpu_)});
    }
    if (exec_) {
      exec_(address & kAddressMask);
    }
    if (step_) {
      const std::uint32_t stack = cpu_.segment(Cpu::kSs).base + cpu_.regs[Cpu::kSp];
      step_({address & kAddressMask, stack & kAddressMask, interrupt});
    }
  }

  Board& board_;
  devices::I80186Peripherals peripherals_;
  // The hooks come before the CPU, whose constructor may ask for a page.
  std::function<void(const emu::TraceLine&)> trace_;
  std::function<void(std::uint64_t)> exec_;
  std::function<void(const Step&)> step_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_;
  std::function<void(std::uint64_t, bool)> ram_access_;
  bool watching_ = false;
  devices::X87* coprocessor_ = nullptr;
  std::int64_t next_event_ = 0;
  Cpu cpu_;
  Bus bus_;
};

} // namespace vitrine::cores
