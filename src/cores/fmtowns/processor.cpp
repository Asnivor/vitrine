// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/fmtowns/processor.h"

#include "devices/cpu/i80386/i80386.h"
#include "devices/cpu/x86/x86_trace.h"

namespace vitrine::cores::fmtowns {
namespace {

using devices::X86Isa;

template <template <class> class Cpu>
class X86Unit final : public ProcessorUnit {
public:
  X86Unit(Board& board, X86Isa isa, std::string name)
      : board_(board), ticks_(static_cast<int>(kTicksPerSecond / board.model().cpu_hz)), isa_(isa),
        name_(std::move(name)) {}

  // ---- the processor's bus ----
  devices::X86Page page(std::uint32_t address) {
    return {board_.read_page(address), board_.write_page(address),
            static_cast<std::uint8_t>(board_.wait_states(address))};
  }
  std::uint8_t read8(std::uint32_t address) {
    begin_access(address);
    return board_.read8(address);
  }
  std::uint16_t read16(std::uint32_t address) {
    begin_access(address);
    const int low = board_.read8(address);
    return static_cast<std::uint16_t>(low | board_.read8(address + 1) << 8);
  }
  std::uint32_t read32(std::uint32_t address) {
    begin_access(address);
    std::uint32_t value = 0;
    for (std::uint32_t i = 0; i < 4; ++i) {
      value |= static_cast<std::uint32_t>(board_.read8(address + i)) << (i * 8);
    }
    return value;
  }
  // For the page tables that a debugger looks through: no time passes.
  [[nodiscard]] std::uint32_t peek32(std::uint32_t address) const {
    std::uint32_t value = 0;
    for (std::uint32_t i = 0; i < 4; ++i) {
      value |= static_cast<std::uint32_t>(board_.peek(address + i)) << (i * 8);
    }
    return value;
  }
  void write8(std::uint32_t address, std::uint8_t value) {
    begin_access(address);
    board_.write8(address, value);
  }
  void write16(std::uint32_t address, std::uint16_t value) {
    begin_access(address);
    board_.write8(address, static_cast<std::uint8_t>(value));
    board_.write8(address + 1, static_cast<std::uint8_t>(value >> 8));
  }
  void write32(std::uint32_t address, std::uint32_t value) {
    begin_access(address);
    for (std::uint32_t i = 0; i < 4; ++i) {
      board_.write8(address + i, static_cast<std::uint8_t>(value >> (i * 8)));
    }
  }
  std::uint8_t in8(std::uint16_t port) {
    board_.advance_to(time());
    return board_.in8(port);
  }
  std::uint16_t in16(std::uint16_t port) {
    board_.advance_to(time());
    return board_.in16(port);
  }
  std::uint32_t in32(std::uint16_t port) {
    const std::uint32_t low = in16(port);
    return low | static_cast<std::uint32_t>(in16(static_cast<std::uint16_t>(port + 2))) << 16;
  }
  void out8(std::uint16_t port, std::uint8_t value) {
    board_.advance_to(time());
    board_.out8(port, value);
  }
  void out16(std::uint16_t port, std::uint16_t value) {
    board_.advance_to(time());
    board_.out16(port, value);
  }
  void out32(std::uint16_t port, std::uint32_t value) {
    out16(port, static_cast<std::uint16_t>(value));
    out16(static_cast<std::uint16_t>(port + 2), static_cast<std::uint16_t>(value >> 16));
  }
  std::uint8_t interrupt_acknowledge() {
    board_.advance_to(time());
    return board_.acknowledge_interrupt();
  }
  void shutdown() { board_.shut_down(); }

  // ---- ProcessorUnit ----
  void set_interrupt(bool level) override { cpu_.set_intr(level); }
  void refresh_pages() override { cpu_.refresh_pages(); }
  void stall(std::int64_t ticks) override { cpu_.stall(static_cast<int>((ticks + ticks_ - 1) / ticks_)); }

  void power_on() override {
    cpu_.regs.fill(0);
    reset();
  }
  void reset() override {
    cpu_.reset();
    cpu_.flush_pages();
    start_ = board_.now() - static_cast<std::int64_t>(cpu_.cycles()) * ticks_;
  }

  void run(const ProcessorHooks& hooks) override {
    if (hooks.any()) {
      run_instructions<true>(hooks);
    } else {
      run_instructions<false>(hooks);
    }
  }

  [[nodiscard]] std::uint64_t cycles() const override { return cpu_.cycles(); }

  void sync_state(emu::StateArchive& archive) override {
    cpu_.sync_state(archive);
    archive.sync("start", start_);
  }

  [[nodiscard]] std::string name() const override { return name_; }
  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override { return devices::x86_registers(cpu_); }
  bool set_register(std::string_view name, std::uint64_t value) override {
    return devices::set_x86_register(cpu_, name, value);
  }
  [[nodiscard]] emu::Disassembly disassemble(std::uint32_t address) override {
    auto line = devices::disassemble_as_cpu(cpu_, address - cpu_.segment(1).base, code_reader(), isa_);
    return {std::move(line.text), line.length};
  }

private:
  [[nodiscard]] std::int64_t time() const { return start_ + static_cast<std::int64_t>(cpu_.cycles()) * ticks_; }

  void begin_access(std::uint32_t address) {
    if (const int waits = board_.wait_states(address); waits != 0) {
      cpu_.stall(waits);
    }
    board_.advance_to(time());
  }

  [[nodiscard]] std::function<std::uint8_t(std::uint32_t)> code_reader() {
    return [this, base = cpu_.segment(1).base](std::uint32_t offset) -> std::uint8_t {
      std::uint32_t physical = 0;
      return cpu_.peek_translate(base + offset, physical) ? board_.peek(physical) : 0xFF;
    };
  }

  void call_hooks(const ProcessorHooks& hooks) {
    const std::uint32_t address = cpu_.segment(1).base + cpu_.ip();
    if (hooks.exec) {
      hooks.exec(address);
    }
    if (hooks.step) {
      hooks.step({address, cpu_.segment(2).base + cpu_.regs[4], false});
    }
    if (hooks.trace) {
      hooks.trace({devices::x86_trace_disassembly(cpu_, code_reader(), isa_), devices::x86_trace_registers(cpu_)});
    }
  }

  template <bool kHooked>
  void run_instructions(const ProcessorHooks& hooks) {
    while (!board_.frame_over()) {
      if constexpr (kHooked) {
        call_hooks(hooks);
      }
      cpu_.step();
      if (time() >= board_.next_event()) {
        board_.advance_to(time());
      } else if (cpu_.halted()) {
        cpu_.skip_to(static_cast<std::uint64_t>((board_.next_event() - start_ + ticks_ - 1) / ticks_));
      }
      if (board_.take_processor_reset()) {
        board_.advance_to(time());
        board_.reset();
        reset();
      }
    }
  }

  Board& board_;
  int ticks_;
  X86Isa isa_;
  std::string name_;
  std::int64_t start_ = 0; // when the processor's clock was 0
  Cpu<X86Unit> cpu_{*this};
};

} // namespace

std::unique_ptr<ProcessorUnit> make_processor(Board& board) {
  switch (board.model().processor) {
  case Processor::I80386Dx: return std::make_unique<X86Unit<devices::I80386Dx>>(board, X86Isa::k80386, "80386DX");
  case Processor::I80386Sx: return std::make_unique<X86Unit<devices::I80386Sx>>(board, X86Isa::k80386, "80386SX");
  case Processor::I80486Sx: return std::make_unique<X86Unit<devices::I80486>>(board, X86Isa::k80486, "80486SX");
  }
  return nullptr;
}

} // namespace vitrine::cores::fmtowns
