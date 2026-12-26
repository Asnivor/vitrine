// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/pc98/processors.h"

#include "devices/cpu/i80286/i80286.h"
#include "devices/cpu/i80386/i80386.h"
#include "devices/cpu/v30/v30.h"
#include "devices/cpu/x86/x86_trace.h"
#include "devices/cpu/x87/x87.h"

#include <format>
#include <optional>

namespace vitrine::cores::pc98 {
namespace {

using devices::X86Isa;
using devices::x86::BusCycle;

// The 8237A's clock is half the V30's, or near it on the others.
constexpr std::int64_t kDmaClock = kMicrosecond / 5;

template <class Cpu>
std::uint32_t code_base(const Cpu& cpu) {
  if constexpr (requires { cpu.segment(1).base; }) {
    return cpu.segment(1).base;
  } else {
    return static_cast<std::uint32_t>(cpu.segments[1]) << 4;
  }
}

template <class Cpu>
std::uint32_t stack_address(const Cpu& cpu) {
  if constexpr (requires { cpu.segment(2).base; }) {
    return cpu.segment(2).base + cpu.regs[4];
  } else {
    return (static_cast<std::uint32_t>(cpu.segments[2]) << 4) + cpu.regs[4];
  }
}

// A byte through the page tables, or FF where there is no page.
std::uint8_t peek_paged(const Board& board, std::uint32_t directory, std::uint32_t linear) {
  const auto entry = [&](std::uint32_t address) {
    std::uint32_t value = 0;
    for (std::uint32_t i = 0; i < 4; ++i) {
      value |= static_cast<std::uint32_t>(board.peek(address + i)) << (i * 8);
    }
    return value;
  };
  const std::uint32_t table = entry(directory | (linear >> 20 & 0xFFC));
  if ((table & 1) == 0) {
    return 0xFF;
  }
  const std::uint32_t page = entry((table & 0xFFFFF000) | (linear >> 10 & 0xFFC));
  return (page & 1) != 0 ? board.peek((page & 0xFFFFF000) | (linear & 0xFFF)) : std::uint8_t{0xFF};
}

template <class Cpu>
std::function<std::uint8_t(std::uint32_t)> code_reader(const Cpu& cpu, const Board& board) {
  if constexpr (requires { cpu.cr3(); }) {
    constexpr std::uint32_t kPaging = 0x80000000;
    if ((cpu.cr0() & kPaging) != 0) {
      return [&board, base = code_base(cpu), directory = cpu.cr3() & 0xFFFFF000](std::uint32_t offset) {
        return peek_paged(board, directory, base + offset);
      };
    }
  }
  return [&board, base = code_base(cpu)](std::uint32_t offset) { return board.peek(base + offset); };
}

template <class Cpu>
void call_hooks(const Cpu& cpu, const Board& board, const ProcessorHooks& hooks, X86Isa isa) {
  const std::uint32_t address = code_base(cpu) + cpu.ip();
  if (hooks.exec) {
    hooks.exec(address);
  }
  if (hooks.step) {
    hooks.step({address, stack_address(cpu), false});
  }
  if (hooks.trace) {
    hooks.trace({devices::x86_trace_disassembly(cpu, code_reader(cpu, board), isa), devices::x86_trace_registers(cpu)});
  }
}

template <class Cpu>
emu::Disassembly disassemble_at(const Cpu& cpu, const Board& board, std::uint32_t address, X86Isa isa) {
  auto line = devices::disassemble_as_cpu(cpu, address - code_base(cpu), code_reader(cpu, board), isa);
  return {std::move(line.text), line.length};
}

// ---- the V30, clock by clock ----

class V30Unit final : public ProcessorUnit {
public:
  explicit V30Unit(Board& board) : board_(board), ticks_(board.machine().cpu_ticks) {}

  // ---- the V30's bus ----
  void bus_start(BusCycle kind, std::uint32_t address, bool) {
    switch (kind) {
    case BusCycle::kIoRead:
    case BusCycle::kIoWrite:
      waits_ = clocks(board_.port_wait(static_cast<int>(address)));
      break;
    case BusCycle::kFetch:
    case BusCycle::kMemoryRead:
    case BusCycle::kMemoryWrite:
      waits_ = address < 0xA0000 ? 0 : clocks(board_.memory_wait(address));
      break;
    default:
      waits_ = 0;
      break;
    }
  }
  bool ready() {
    if (waits_ > 0) {
      --waits_;
      return false;
    }
    return true;
  }
  std::uint16_t bus_read(BusCycle kind, std::uint32_t address, bool word) {
    switch (kind) {
    case BusCycle::kInterruptAcknowledge:
      return board_.acknowledge_interrupt();
    case BusCycle::kIoRead: {
      const int port = static_cast<int>(address & 0xFFFF);
      return word ? board_.in16(port) : board_.in8(port);
    }
    default:
      return word ? board_.read16(address) : board_.read8(address);
    }
  }
  void bus_write(BusCycle kind, std::uint32_t address, std::uint16_t value, bool word) {
    if (kind == BusCycle::kIoWrite) {
      const int port = static_cast<int>(address & 0xFFFF);
      if (word) {
        board_.out16(port, value);
      } else {
        board_.out8(port, static_cast<std::uint8_t>(value));
      }
    } else if (word) {
      board_.write16(address, value);
    } else {
      board_.write8(address, static_cast<std::uint8_t>(value));
    }
  }
  void tick() {
    board_.advance_to(board_.now() + ticks_);
    if (held_ || board_.dma_active()) {
      clock_dma();
    }
  }

  // ---- ProcessorUnit ----
  void set_interrupt(bool level) override { cpu_.set_intr(level); }
  void refresh_pages() override {}
  void stall(std::int64_t) override {}

  void power_on() override {
    cpu_.power_on();
    reset();
  }
  void reset() override {
    waits_ = 0;
    held_ = false;
    cpu_.set_hold(false);
    cpu_.reset();
  }

  void run(const ProcessorHooks& hooks) override {
    const bool hooked = hooks.any();
    while (!board_.frame_over()) {
      if (hooked) {
        call_hooks(cpu_, board_, hooks, X86Isa::kV20);
      }
      cpu_.step();
      if (board_.take_processor_reset()) {
        reset();
      }
    }
  }

  [[nodiscard]] std::uint64_t cycles() const override { return cpu_.cycles(); }

  void sync_state(emu::StateArchive& archive) override {
    cpu_.sync_state(archive);
    archive.sync("waits", waits_);
    archive.sync("held", held_);
    archive.sync("dma_phase", dma_phase_);
  }

  [[nodiscard]] std::string name() const override { return "V30"; }
  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override { return devices::x86_registers(cpu_); }
  bool set_register(std::string_view name, std::uint64_t value) override {
    return devices::set_x86_register(cpu_, name, value);
  }
  [[nodiscard]] emu::Disassembly disassemble(std::uint32_t address) const override {
    return disassemble_at(cpu_, board_, address, X86Isa::kV20);
  }

private:
  [[nodiscard]] int clocks(std::int64_t ticks) const { return static_cast<int>((ticks + ticks_ - 1) / ticks_); }

  void clock_dma() {
    dma_phase_ = !dma_phase_;
    if (dma_phase_) {
      return;
    }
    board_.grant_dma(held_ && cpu_.hlda());
    board_.clock_dma();
    held_ = board_.dma_requests_bus();
    cpu_.set_hold(held_);
  }

  Board& board_;
  int ticks_;
  int waits_ = 0;
  bool held_ = false;
  bool dma_phase_ = false;
  devices::V30<V30Unit> cpu_{*this};
};

// ---- the 80286 and later, an instruction at a time ----

template <template <class> class Cpu>
class X86Unit final : public ProcessorUnit {
public:
  X86Unit(Board& board, X86Isa isa, std::string name)
      : board_(board), ticks_(board.machine().cpu_ticks), isa_(isa), name_(std::move(name)) {
    if (board.machine().coprocessor) {
      coprocessor_.emplace(devices::X87Model::k80486);
    }
  }

  devices::X87* coprocessor() { return coprocessor_ ? &*coprocessor_ : nullptr; }
  void processor_extension_error() { board_.coprocessor_error(); }

  // ---- the processor's bus ----
  devices::X86Page page(std::uint32_t address) { return {board_.read_page(address), board_.write_page(address), 0}; }
  std::uint8_t read8(std::uint32_t address) {
    wait_for_memory(address);
    return board_.read8(address);
  }
  std::uint16_t read16(std::uint32_t address) {
    wait_for_memory(address);
    return board_.read16(address);
  }
  std::uint32_t read32(std::uint32_t address) {
    const std::uint32_t low = read16(address);
    return low | static_cast<std::uint32_t>(read16(address + 2)) << 16;
  }
  void write8(std::uint32_t address, std::uint8_t value) {
    wait_for_memory(address);
    board_.write8(address, value);
  }
  void write16(std::uint32_t address, std::uint16_t value) {
    wait_for_memory(address);
    board_.write16(address, value);
  }
  void write32(std::uint32_t address, std::uint32_t value) {
    write16(address, static_cast<std::uint16_t>(value));
    write16(address + 2, static_cast<std::uint16_t>(value >> 16));
  }
  std::uint8_t in8(std::uint16_t port) {
    wait_for_port(port);
    return board_.in8(port);
  }
  std::uint16_t in16(std::uint16_t port) {
    wait_for_port(port);
    return board_.in16(port);
  }
  std::uint32_t in32(std::uint16_t port) {
    const std::uint32_t low = in16(port);
    return low | static_cast<std::uint32_t>(in16(static_cast<std::uint16_t>(port + 2))) << 16;
  }
  void out8(std::uint16_t port, std::uint8_t value) {
    wait_for_port(port);
    board_.out8(port, value);
  }
  void out16(std::uint16_t port, std::uint16_t value) {
    wait_for_port(port);
    board_.out16(port, value);
  }
  void out32(std::uint16_t port, std::uint32_t value) {
    out16(port, static_cast<std::uint16_t>(value));
    out16(static_cast<std::uint16_t>(port + 2), static_cast<std::uint16_t>(value >> 16));
  }
  std::uint8_t interrupt_acknowledge() {
    board_.advance_to(time());
    (void)board_.acknowledge_interrupt();
    return board_.acknowledge_interrupt();
  }
  void shutdown() {
    reset_ = true;
    board_.reset_processor();
  }

  // ---- ProcessorUnit ----
  void set_interrupt(bool level) override { cpu_.set_intr(level); }
  void refresh_pages() override { cpu_.refresh_pages(); }
  void stall(std::int64_t ticks) override { cpu_.stall(clocks(ticks)); }

  void power_on() override {
    cpu_.regs.fill(0);
    reset();
  }
  void reset() override {
    reset_ = false;
    cpu_.reset();
    cpu_.flush_pages();
    start_ = board_.now() - static_cast<std::int64_t>(cpu_.cycles()) * ticks_;
  }

  void run(const ProcessorHooks& hooks) override {
    const bool hooked = hooks.any();
    while (!board_.frame_over()) {
      if (hooked) {
        call_hooks(cpu_, board_, hooks, isa_);
      }
      cpu_.step();
      if (time() >= board_.next_event()) {
        board_.advance_to(time());
      } else if (cpu_.halted()) {
        cpu_.skip_to(static_cast<std::uint64_t>((board_.next_event() - start_ + ticks_ - 1) / ticks_));
      }
      if (board_.dma_active()) {
        run_dma();
      }
      if (const bool asked = board_.take_processor_reset(); reset_ || asked) {
        board_.advance_to(time());
        reset();
      }
    }
  }

  [[nodiscard]] std::uint64_t cycles() const override { return cpu_.cycles(); }

  void sync_state(emu::StateArchive& archive) override {
    cpu_.sync_state(archive);
    archive.sync("start", start_);
    archive.sync("reset", reset_);
    if (coprocessor_) {
      coprocessor_->sync_state(archive);
    }
  }

  [[nodiscard]] std::string name() const override { return name_; }
  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override { return devices::x86_registers(cpu_); }
  bool set_register(std::string_view name, std::uint64_t value) override {
    return devices::set_x86_register(cpu_, name, value);
  }
  [[nodiscard]] emu::Disassembly disassemble(std::uint32_t address) const override {
    return disassemble_at(cpu_, board_, address, isa_);
  }

private:
  [[nodiscard]] std::int64_t time() const { return start_ + static_cast<std::int64_t>(cpu_.cycles()) * ticks_; }
  [[nodiscard]] int clocks(std::int64_t ticks) const { return static_cast<int>((ticks + ticks_ - 1) / ticks_); }

  void wait_for_memory(std::uint32_t address) {
    if (const std::int64_t wait = board_.memory_wait(address); wait != 0) {
      cpu_.stall(clocks(wait));
      board_.advance_to(time());
    }
  }
  void wait_for_port(int port) {
    cpu_.stall(clocks(board_.port_wait(port)));
    board_.advance_to(time());
  }

  // The processor gives the bus away between instructions here, and waits for it.
  void run_dma() {
    int count = 0;
    do {
      board_.grant_dma(board_.dma_requests_bus());
      board_.clock_dma();
      ++count;
    } while (board_.dma_requests_bus() && count < 1000);
    board_.grant_dma(false);
    cpu_.stall(clocks(count * kDmaClock));
  }

  Board& board_;
  int ticks_;
  X86Isa isa_;
  std::string name_;
  std::int64_t start_ = 0; // when the processor's clock was 0
  bool reset_ = false;
  std::optional<devices::X87> coprocessor_;
  Cpu<X86Unit> cpu_{*this};
};

} // namespace

std::unique_ptr<ProcessorUnit> make_processor(Board& board) {
  switch (board.machine().processor) {
  case Processor::V30:
    return std::make_unique<V30Unit>(board);
  case Processor::I80286:
    return std::make_unique<X86Unit<devices::I80286>>(board, X86Isa::k80286, "80286");
  case Processor::I80386Sx:
    return std::make_unique<X86Unit<devices::I80386Sx>>(board, X86Isa::k80386, "80386SX");
  case Processor::I80486:
    return std::make_unique<X86Unit<devices::I80486>>(board, X86Isa::k80486, "80486");
  }
  return nullptr;
}

} // namespace vitrine::cores::pc98
