// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (c) Aaron Giles
// Derived from: MAME @ db241df3f0 src/devices/cpu/jaguar/jaguar.cpp (what the instructions do)
// Modifications: Copyright (C) 2026 Vitrine contributors

// The RISC processor of the Atari Jaguar, which is in the console twice: as the GPU in Tom and as the DSP in Jerry.
// Two banks of 32 registers, 64 instructions of 16 bits, a scoreboard that lets results arrive late. See README.md for
// the timing and where it is from.

#pragma once

#include "common/least.h"
#include "devices/cpu/jrisc/jrisc_disassembler.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <span>
#include <utility>

namespace vitrine::devices {

// Link is called directly and has, for each of the two (`kDsp` says which):
//   template <bool kDsp> std::uint32_t risc_read(std::uint32_t address, int bytes);       // outside the chip
//   template <bool kDsp> void risc_write(std::uint32_t address, std::uint32_t value, int bytes);
//   template <bool kDsp> int risc_wait(std::uint32_t address, int bytes, bool write, std::int64_t time);
//       // how long that access takes, and it takes it from the bus
//   template <bool kDsp> std::uint32_t risc_local_read(std::uint32_t address);            // registers beside the core
//   template <bool kDsp> void risc_local_write(std::uint32_t address, std::uint32_t value);
//   template <bool kDsp> void risc_calls_host();                                           // its interrupt to the
//   68000
template <class Link, bool kDsp>
class JaguarRisc {
public:
  static constexpr std::size_t kRamWords = kDsp ? 0x800 : 0x400;
  static constexpr std::uint32_t kRamStart = kDsp ? 0xF1B000 : 0xF03000;
  static constexpr std::uint32_t kLocalStart = kDsp ? 0xF1A000 : 0xF02000;
  static constexpr std::uint32_t kLocalEnd = kDsp ? 0xF20000 : 0xF04000;
  static constexpr std::uint32_t kRegisters = kDsp ? 0xF1A100 : 0xF02100;
  static constexpr std::uint32_t kRegistersSize = 0x24;
  static constexpr unsigned kInterrupts = kDsp ? 6 : 5;

  explicit JaguarRisc(Link& link) : link_(link) {}

  // The registers and the memory keep what they have at a reset; at power-on they are cleared.
  void power_on() {
    wake();
    registers_.fill(0);
    ram_.fill(0);
    reset();
  }
  void reset() {
    wake();
    flags_ = 0;
    enabled_ = latched_ = 0;
    masked_ = page_ = false;
    bank_ = 0;
    bank_delay_ = 0;
    go_ = single_step_ = single_go_ = summing_ = false;
    pc_ = kRamStart;
    matrix_control_ = matrix_address_ = 0;
    modulo_ = 0xFFFFFFFF;
    high_data_ = 0;
    divide_fraction_ = false;
    remainder_ = 0;
    accumulator_ = 0;
    ready_.fill(0);
    flags_ready_ = memory_ready_ = gate_ready_ = divider_ready_ = 0;
    write_backs_.fill({});
    divided_ = kNone;
    divided_old_ = 0;
  }

  // ---- the host's side ----
  [[nodiscard]] std::span<std::uint32_t> ram() {
    wake();
    return ram_;
  }
  [[nodiscard]] std::uint32_t read_ram(std::uint32_t address) const { return ram_[address >> 2 & (kRamWords - 1)]; }
  void write_ram(std::uint32_t address, std::uint32_t value) {
    if (std::uint32_t& word = ram_[address >> 2 & (kRamWords - 1)]; word != value) {
      wake();
      word = value;
    }
  }

  // `offset` is from kRegisters, of a long word.
  [[nodiscard]] std::uint32_t read_register(std::uint32_t offset) {
    if (offset >> 2 == 0 || offset >> 2 == 4) { // the others don't change in a loop that waits
      wake();
    }
    switch (offset >> 2) {
    case 0:
      return flags_ | (masked_ ? kMask : 0U) | (enabled_ & 0x1FU) << 4 | (page_ ? kPage : 0U) |
             (kDsp ? (enabled_ & 0x20U) << 11 : 0U);
    case 4:
      return pc_;
    case 5:
      return (go_ ? 1U : 0U) | (single_step_ ? 8U : 0U) | (latched_ & 0x1FU) << 6 | kVersion << 12 |
             (kDsp ? (latched_ & 0x20U) << 11 : 0U);
    case 6:
      return kDsp ? modulo_ : high_data_;
    case 7:
      return remainder_;
    case 8:
      return static_cast<std::uint32_t>(accumulator_ >> 32 & 0xFF) | (accumulator_ < 0 ? 0xFFFFFF00U : 0U);
    default:
      return 0;
    }
  }
  void write_register(std::uint32_t offset, std::uint32_t value, bool own = false) {
    wake();
    switch (offset >> 2) {
    case 0:
      write_flags(value, own);
      break;
    case 1:
      matrix_control_ = value & 0x1F;
      break;
    case 2:
      matrix_address_ = value & 0xFFC;
      break;
    case 4:
      pc_ = value & 0xFFFFFE;
      break;
    case 5:
      write_control(value);
      break;
    case 6:
      (kDsp ? modulo_ : high_data_) = value;
      break;
    case 7:
      divide_fraction_ = (value & 1) != 0;
      break;
    default:
      break;
    }
  }

  // One of the chip's interrupts. What isn't enabled isn't kept either.
  void interrupt(unsigned which) {
    if (const auto latched = static_cast<std::uint8_t>(latched_ | (enabled_ & 1U << which)); latched != latched_) {
      wake();
      latched_ = latched;
    }
  }

  [[nodiscard]] bool running() const { return go_ && (!single_step_ || single_go_); }

  // ---- running ----
  // It runs until its own time reaches `end`; it may be a few ticks past that. A stopped one's time goes on.
  void run(std::int64_t end) {
    if (waits_) {
      wait_until(end);
      return;
    }
    while (time_ < end) {
      if (!running()) {
        time_ = end;
        return;
      }
      const std::uint32_t here = step();
      if (pc_ <= here && here - pc_ < kLongestLoop) {
        look_at_loop(here);
        if (waits_) {
          wait_until(end);
          return;
        }
      }
    }
  }
  [[nodiscard]] std::int64_t time() const { return time_; }
  void set_time(std::int64_t time) {
    if (time != time_) {
      wake();
      time_ = time;
    }
  }

  // ---- for the tools ----
  [[nodiscard]] std::uint32_t pc() {
    wake();
    return pc_;
  }
  void set_pc(std::uint32_t pc) {
    wake();
    pc_ = pc & 0xFFFFFE;
  }
  [[nodiscard]] std::uint32_t reg(unsigned index) {
    wake();
    return registers_[bank_ + index];
  }
  [[nodiscard]] std::uint32_t reg_of_bank(unsigned bank, unsigned index) {
    wake();
    return registers_[bank * 32 + index];
  }
  void set_reg(unsigned index, std::uint32_t value) {
    wake();
    registers_[bank_ + index] = value;
  }
  void set_step_hook(std::function<void(std::uint32_t)> hook) {
    wake();
    step_hook_ = std::move(hook);
  }

  void sync_state(emu::StateArchive& archive) {
    wake();
    anchor_ = kNowhere;
    archive.section(kDsp ? "jrisc_dsp" : "jrisc_gpu", 1, [&] {
      archive.sync_array("registers", std::span(registers_));
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("ready", std::span(ready_));
      for (WriteBack& write : write_backs_) {
        archive.sync("write_time", write.time);
        archive.sync("write_register", write.index);
      }
      archive.sync("time", time_);
      archive.sync("flags_ready", flags_ready_);
      archive.sync("memory_ready", memory_ready_);
      archive.sync("gate_ready", gate_ready_);
      archive.sync("divider_ready", divider_ready_);
      archive.sync("accumulator", accumulator_);
      archive.sync("pc", pc_);
      archive.sync("flags", flags_);
      archive.sync("matrix_control", matrix_control_);
      archive.sync("matrix_address", matrix_address_);
      archive.sync("modulo", modulo_);
      archive.sync("high_data", high_data_);
      archive.sync("remainder", remainder_);
      archive.sync("divided_old", divided_old_);
      archive.sync("divided", divided_);
      archive.sync("bank", bank_);
      archive.sync("bank_delay", bank_delay_);
      archive.sync("enabled", enabled_);
      archive.sync("latched", latched_);
      archive.sync("masked", masked_);
      archive.sync("page", page_);
      archive.sync("go", go_);
      archive.sync("single_step", single_step_);
      archive.sync("single_go", single_go_);
      archive.sync("divide_fraction", divide_fraction_);
      archive.sync("summing", summing_);
    });
  }

private:
  static constexpr std::uint32_t kZero = 1;
  static constexpr std::uint32_t kCarry = 2;
  static constexpr std::uint32_t kNegative = 4;
  static constexpr std::uint32_t kMask = 8;
  static constexpr std::uint32_t kPage = 0x4000;
  static constexpr std::uint32_t kVersion = 2;
  static constexpr std::uint32_t kNone = 0xFF;
  static constexpr int kInterruptTicks = 12;

  // An instruction, a jump with the one after it. It answers with its address.
  std::uint32_t step() {
    settle_bank();
    if ((latched_ & enabled_) != 0 && !masked_ && bank_delay_ == 0 && !summing_) {
      enter_interrupt();
    }
    if (step_hook_) [[unlikely]] {
      step_hook_(pc_);
    }
    const std::uint16_t op = fetch(pc_);
    const std::uint32_t here = pc_;
    pc_ += 2;
    execute(op, here);
    single_go_ = false;
    return here;
  }

  // ---- loops that wait ----
  // Programs wait for an interrupt or a word in their memory in a short loop, the DSP for most of its time. Once a
  // round leaves everything as it was, or only adds the same to some registers, rounds are passed over until something
  // comes from outside. The last two are executed then, so that all is as if every one had been.
  static constexpr std::uint32_t kNowhere = 0xFFFFFFFF;
  static constexpr std::uint32_t kLongestLoop = 64; // bytes
  static constexpr std::int64_t kLongestRound = 255;
  static constexpr int kPause = 16; // rounds before a loop that didn't wait is looked at again

  struct WriteBack {
    std::int64_t time = -1;
    std::uint32_t index = kNone;
  };
  // What may differ from one round to the next while nothing is written or asked for outside the registers.
  struct Moment {
    std::array<std::uint32_t, 64> registers;
    std::array<std::int64_t, 64> ready;
    std::array<WriteBack, 2> write_backs;
    std::int64_t time, flags_ready, memory_ready, gate_ready, divider_ready;
    std::uint32_t pc, flags;
  };
  [[nodiscard]] Moment moment() const {
    return {registers_,    ready_,      write_backs_,   time_, flags_ready_,
            memory_ready_, gate_ready_, divider_ready_, pc_,   flags_};
  }
  void restore(const Moment& from) {
    registers_ = from.registers;
    ready_ = from.ready;
    write_backs_ = from.write_backs;
    time_ = from.time;
    flags_ready_ = from.flags_ready;
    memory_ready_ = from.memory_ready;
    gate_ready_ = from.gate_ready;
    divider_ready_ = from.divider_ready;
    pc_ = from.pc;
    flags_ = from.flags;
  }

  // Whether the results that are still to come are as far away in both.
  [[nodiscard]] static bool as_far(const Moment& one, const Moment& other) {
    const auto same = [&](std::int64_t a, std::int64_t b) {
      return std::max(a - one.time, std::int64_t{0}) == std::max(b - other.time, std::int64_t{0});
    };
    for (std::size_t index = 0; index < one.ready.size(); ++index) {
      if (!same(one.ready[index], other.ready[index])) {
        return false;
      }
    }
    for (std::size_t index = 0; index < one.write_backs.size(); ++index) {
      const WriteBack &a = one.write_backs[index], &b = other.write_backs[index];
      if ((a.time >= one.time || b.time >= other.time) &&
          (a.time - one.time != b.time - other.time || a.index != b.index)) {
        return false;
      }
    }
    return same(one.flags_ready, other.flags_ready) && same(one.memory_ready, other.memory_ready) &&
           same(one.gate_ready, other.gate_ready) && same(one.divider_ready, other.divider_ready);
  }

  // Whether the registers that aren't as they were a round before only count: numbers that are the same in each round
  // are added to them, and nothing else in the loop reads them or the flags that it leaves.
  [[nodiscard]] bool only_counts(std::uint32_t jump, const Moment& before) const {
    const auto counter = [&](unsigned index) { return registers_[bank_ + index] != before.registers[bank_ + index]; };
    const auto word = [&](std::uint32_t address) {
      const std::uint32_t both = ram_[address >> 2 & (kRamWords - 1)];
      return (address & 2) != 0 ? both & 0xFFFF : both >> 16;
    };
    bool flags_count = false; // they are a counter's
    bool flags_matter = false;
    const auto fits = [&](std::uint32_t op) {
      const unsigned code = op >> 10, source = op >> 5 & 31, target = op & 31;
      if (code == 0 || code == 2 || code == 3 || code == 6 || code == 7) { // ADD, ADDQ, ADDQT, SUBQ, SUBQT
        flags_count = flags_count || (counter(target) && code != 3 && code != 7);
        return code != 0 || !counter(source);
      }
      if (code == 57) { // NOP
        return true;
      }
      flags_matter = flags_matter || code == 1 || code == 5; // with the carry
      const bool reads_source = kReads[code] == kSource || kReads[code] == kBoth || code >= 58;
      const bool has_base = (code >= 43 && code <= 50) || code >= 58;
      return code != 36 && code != 52 && code != 53 && !counter(target) && !(reads_source && counter(source)) &&
             !(has_base && (counter(14) || counter(15)));
    };
    for (std::uint32_t index = bank_ ^ 32U, end = index + 32; index < end; ++index) {
      if (registers_[index] != before.registers[index]) {
        return false;
      }
    }
    if (!is_ram(pc_) || !is_ram(jump + 2)) {
      return false;
    }
    std::uint32_t at = pc_;
    while (at < jump) {
      const std::uint32_t op = word(at);
      if (!fits(op)) {
        return false;
      }
      at += op >> 10 == 38 ? 6 : 2;
    }
    const std::uint32_t last = word(jump), after = word(jump + 2);
    flags_matter = flags_matter || (last & 31) != 0;
    const bool jumps = last >> 10 == 53 || (last >> 10 == 52 && !counter(last >> 5 & 31));
    return at == jump && jumps && after >> 10 != 38 && fits(after) &&
           (flags_count ? !flags_matter : flags_ == before.flags);
  }

  // At the start of a round, after the jump back to it.
  void look_at_loop(std::uint32_t jump) {
    if (pc_ != anchor_ || deeds_ != anchor_deeds_) {
      anchor_ = pc_;
      anchor_deeds_ = deeds_;
      anchor_time_ = time_;
      rounds_ = 0;
      return;
    }
    const std::int64_t period = time_ - anchor_time_;
    anchor_time_ = time_;
    if (++rounds_ <= 0) {
      return;
    }
    if (rounds_ == 1 || period != period_) {
      period_ = period;
      rounds_ = 1;
      before_ = moment();
      return;
    }
    const bool interrupted = (latched_ & enabled_) != 0 && !masked_;
    const bool same = registers_ == before_.registers && flags_ == before_.flags;
    if (period > kLongestRound || interrupted || bank_delay_ != 0 || step_hook_ || !as_far(before_, moment()) ||
        !(same || only_counts(jump, before_))) {
      rounds_ = -kPause;
      return;
    }
    for (std::size_t index = 0; index < registers_.size(); ++index) {
      each_round_[index] = registers_[index] - before_.registers[index];
    }
    // One round more, to see where its instructions end.
    before_ = moment();
    std::size_t clock = 0;
    while (time_ < before_.time + period) {
      step();
      const std::int64_t end = time_ - before_.time;
      for (; clock <= static_cast<std::size_t>(std::min(end, period)); ++clock) {
        ends_[clock] = static_cast<std::uint8_t>(std::min(end, period));
      }
    }
    ends_[0] = 0;
    waits_ = time_ == before_.time + period && pc_ == anchor_ && deeds_ == anchor_deeds_;
    if (waits_) {
      restore(before_);
    } else { // it is executed all the same
      anchor_ = kNowhere;
    }
  }

  void wait_until(std::int64_t end) {
    if (end > time_) {
      const std::int64_t clocks = end - before_.time;
      time_ = end - clocks % period_ + ends_[static_cast<std::size_t>(clocks % period_)];
    }
  }

  void wake() {
    if (!waits_) {
      return;
    }
    waits_ = false;
    anchor_ = kNowhere;
    const std::int64_t end = time_;
    time_ = before_.time;
    if (const std::int64_t passed = (end - time_) / period_ - 2; passed > 0) {
      const std::int64_t clocks = passed * period_;
      const auto put_off = [&](std::int64_t& ready) { ready += ready > before_.time ? clocks : 0; };
      for (std::size_t index = 0; index < registers_.size(); ++index) {
        registers_[index] += static_cast<std::uint32_t>(passed) * each_round_[index];
        put_off(ready_[index]);
      }
      for (WriteBack& write : write_backs_) {
        write.time += write.time >= before_.time ? clocks : 0;
      }
      put_off(flags_ready_);
      put_off(memory_ready_);
      put_off(gate_ready_);
      put_off(divider_ready_);
      time_ += clocks;
    }
    while (time_ < end) {
      step();
    }
  }

  // ---- the flags and the control register ----
  // What the processor stores there itself reaches the bank and the mask one instruction late.
  void write_flags(std::uint32_t value, bool own) {
    flags_ = value & (kZero | kCarry | kNegative);
    enabled_ = static_cast<std::uint8_t>((value >> 4 & 0x1F) | (kDsp ? value >> 11 & 0x20 : 0U));
    const std::uint32_t cleared = (value >> 9 & 0x1F) | (kDsp ? value >> 12 & 0x20 : 0U);
    latched_ = static_cast<std::uint8_t>(latched_ & ~cleared);
    page_ = (value & kPage) != 0;
    if ((value & kMask) == 0) {
      masked_ = false;
    }
    if (own) {
      bank_delay_ = 2;
    } else {
      choose_bank();
    }
  }
  void choose_bank() {
    bank_delay_ = 0;
    bank_ = page_ && !masked_ ? 32 : 0;
  }
  void settle_bank() {
    if (bank_delay_ != 0 && --bank_delay_ == 0) {
      choose_bank();
    }
  }

  void write_control(std::uint32_t value) {
    const bool was = go_;
    go_ = (value & 1) != 0;
    single_step_ = (value & 8) != 0;
    single_go_ = (value & 0x10) != 0;
    if (go_ && !was) {
      ready_.fill(time_);
      divided_ = kNone;
    }
    if ((value & 2) != 0) {
      link_.template risc_calls_host<kDsp>();
    }
    if ((value & 4) != 0) {
      interrupt(0);
    }
  }

  void enter_interrupt() {
    ++deeds_;
    const unsigned waiting = latched_ & enabled_;
    const auto which = static_cast<std::uint32_t>(std::bit_width(waiting) - 1);
    masked_ = true;
    choose_bank();
    registers_[31] -= 4;
    time_ += kInterruptTicks;
    store_long(registers_[31], pc_ - 2);
    pc_ = kRamStart + which * 16;
    registers_[30] = pc_;
    ready_[30] = ready_[31] = time_;
  }

  // ---- memory ----
  static constexpr bool is_ram(std::uint32_t address) { return address - kRamStart < kRamWords * 4; }
  static constexpr bool is_local(std::uint32_t address) { return address - kLocalStart < kLocalEnd - kLocalStart; }

  std::uint16_t fetch(std::uint32_t address) {
    if (is_ram(address)) [[likely]] {
      const std::uint32_t both = ram_[address >> 2 & (kRamWords - 1)];
      return static_cast<std::uint16_t>((address & 2) != 0 ? both & 0xFFFF : both >> 16);
    }
    ++deeds_;
    if ((address & 2) == 0) { // it takes two instructions at a time
      time_ += link_.template risc_wait<kDsp>(address, 4, false, time_);
    }
    return static_cast<std::uint16_t>(link_.template risc_read<kDsp>(address, 2));
  }

  std::uint32_t load_local(std::uint32_t address) {
    if (is_ram(address)) {
      return ram_[address >> 2 & (kRamWords - 1)];
    }
    ++deeds_;
    if (const std::uint32_t offset = address - kRegisters; offset < kRegistersSize) {
      return read_register(offset);
    }
    return link_.template risc_local_read<kDsp>(address & ~3U);
  }
  void store_local(std::uint32_t address, std::uint32_t value) {
    if (is_ram(address)) {
      std::uint32_t& word = ram_[address >> 2 & (kRamWords - 1)];
      deeds_ += word != value ? 1U : 0U;
      word = value;
      return;
    }
    ++deeds_;
    if (const std::uint32_t offset = address - kRegisters; offset < kRegistersSize) {
      write_register(offset, value, true);
    } else {
      link_.template risc_local_write<kDsp>(address & ~3U, value);
    }
  }
  void store_long(std::uint32_t address, std::uint32_t value) {
    address &= 0xFFFFFF;
    if (is_local(address)) {
      store_local(address, value);
    } else {
      ++deeds_;
      time_ += link_.template risc_wait<kDsp>(address, 4, true, time_);
      link_.template risc_write<kDsp>(address, value, 4);
    }
  }

  // The memory unit does one thing at a time; behind it the gate to the outside does as well.
  static constexpr int kLoadTicks = 2;
  static constexpr int kIndexedTicks = 4;
  static constexpr int kIndexedStoreTicks = 3;
  static constexpr int kGateOverlap = 6; // so much before a load's end the next may begin

  void load(std::uint32_t address, unsigned target, int bytes, bool indexed) {
    address &= 0xFFFFFF;
    time_ = std::max(time_, memory_ready_);
    std::uint32_t value = 0;
    std::int64_t ready = 0;
    if (is_local(address)) { // whatever its size, all 32 bits arrive
      value = load_local(address);
      ready = time_ + (indexed ? kIndexedTicks : kLoadTicks);
      memory_ready_ = ready;
    } else {
      ++deeds_;
      const std::int64_t start = std::max(time_, gate_ready_);
      ready = start + link_.template risc_wait<kDsp>(address, bytes, false, start) + (indexed ? 2 : 0);
      gate_ready_ = std::max(start, ready - kGateOverlap);
      memory_ready_ = start + (indexed ? kIndexedTicks : kLoadTicks);
      if (bytes == 8) {
        high_data_ = link_.template risc_read<kDsp>(address & ~7U, 4);
        value = link_.template risc_read<kDsp>((address & ~7U) + 4, 4);
      } else {
        value = link_.template risc_read<kDsp>(address, bytes);
      }
    }
    set_late(target, value, ready);
    ++time_;
  }

  void store(std::uint32_t address, std::uint32_t value, int bytes, bool indexed) {
    address &= 0xFFFFFF;
    time_ = std::max(time_, memory_ready_);
    if (is_local(address)) {
      store_local(address, value);
      memory_ready_ = time_ + (indexed ? kIndexedTicks : kLoadTicks);
      time_ += indexed ? kIndexedStoreTicks : 1;
      return;
    }
    ++deeds_;
    time_ = std::max(time_, gate_ready_);
    gate_ready_ = time_ + link_.template risc_wait<kDsp>(address, bytes, true, time_);
    memory_ready_ = time_ + 1;
    if (bytes == 8) {
      link_.template risc_write<kDsp>(address & ~7U, high_data_, 4);
      link_.template risc_write<kDsp>((address & ~7U) + 4, value, 4);
    } else {
      link_.template risc_write<kDsp>(address, value, bytes);
    }
    ++time_;
  }

  // ---- the scoreboard ----
  // A result goes into the registers two ticks after its instruction, and needs one of their two ports for it unless
  // that instruction's own operand is the very register. So an instruction that reads two others waits.
  void wait_for(unsigned index) { time_ = std::max(time_, ready_[bank_ + index]); }
  void wait_for_two(unsigned source, unsigned target) {
    const std::uint32_t first = bank_ + source;
    const std::uint32_t second = bank_ + target;
    time_ = greatest(time_, ready_[first], ready_[second]);
    if (source == target) {
      return;
    }
    for (int turn = 0; turn < 2; ++turn) {
      for (const WriteBack& write : write_backs_) {
        if (write.time == time_ && write.index != first && write.index != second) {
          ++time_;
          break;
        }
      }
    }
  }
  void wait_for_flags() { time_ = std::max(time_, flags_ready_); }

  void write_back(std::uint32_t index, std::int64_t time) {
    write_backs_[1] = write_backs_[0];
    write_backs_[0] = {time, index};
  }
  void set_result(unsigned target, std::uint32_t value) {
    const std::uint32_t index = bank_ + target;
    registers_[index] = value;
    ready_[index] = time_ + 2;
    write_back(index, time_ + 2);
    ++time_;
  }
  void set_moved(unsigned target, std::uint32_t value) {
    registers_[bank_ + target] = value;
    ready_[bank_ + target] = time_ + 1;
    ++time_;
  }
  void set_late(unsigned target, std::uint32_t value, std::int64_t ready) {
    const std::uint32_t index = bank_ + target;
    registers_[index] = value;
    ready_[index] = ready;
    write_back(index, ready);
  }

  void set_flags_zn(std::uint32_t value) {
    flags_ = (flags_ & kCarry) | (value == 0 ? kZero : 0U) | (value >> 29 & kNegative);
    flags_ready_ = time_ + 2;
  }
  void set_flags(std::uint32_t value, bool carry) {
    flags_ = (carry ? kCarry : 0U) | (value == 0 ? kZero : 0U) | (value >> 29 & kNegative);
    flags_ready_ = time_ + 2;
  }
  [[nodiscard]] bool condition(unsigned code) const {
    const std::uint32_t tested = (code & 0x10) != 0 ? kNegative : kCarry;
    return !((code & 1) != 0 && (flags_ & kZero) != 0) && !((code & 2) != 0 && (flags_ & kZero) == 0) &&
           !((code & 4) != 0 && (flags_ & tested) != 0) && !((code & 8) != 0 && (flags_ & tested) == 0);
  }

  // ---- arithmetic ----
  void add(unsigned target, std::uint32_t a, std::uint32_t b, std::uint32_t carry) {
    const std::uint64_t sum = std::uint64_t{a} + b + carry;
    const auto result = static_cast<std::uint32_t>(sum & 0xFFFFFFFF);
    set_flags(result, sum >> 32 != 0);
    set_result(target, result);
  }
  std::uint32_t subtract(std::uint32_t a, std::uint32_t b, std::uint32_t borrow) {
    const std::uint32_t result = a - b - borrow;
    set_flags(result, std::uint64_t{b} + borrow > a);
    return result;
  }
  void logical(unsigned target, std::uint32_t result) {
    set_flags_zn(result);
    set_result(target, result);
  }
  void shifted(unsigned target, std::uint32_t result, bool carry) {
    set_flags(result, carry);
    set_result(target, result);
  }
  void saturate(unsigned target, std::int32_t low, std::int32_t high) {
    const auto value = static_cast<std::int32_t>(registers_[bank_ + target]);
    logical(target, static_cast<std::uint32_t>(std::clamp(value, low, high)));
  }
  static std::int32_t signed_product(std::uint32_t a, std::uint32_t b) {
    return static_cast<std::int16_t>(a & 0xFFFF) * static_cast<std::int16_t>(b & 0xFFFF);
  }
  void accumulate(std::int64_t value) {
    ++deeds_;
    if constexpr (kDsp) { // 40 bits
      accumulator_ = static_cast<std::int64_t>(static_cast<std::uint64_t>(value) << 24) >> 24;
    } else {
      accumulator_ = static_cast<std::int32_t>(value & 0xFFFFFFFF);
    }
  }

  // Two bits a tick, not restoring: what is left isn't put right after the last step, so after an even quotient it is
  // short of a divisor.
  void divide(unsigned source, unsigned target) {
    static constexpr int kTicks = 16;
    ++deeds_;
    time_ = std::max(time_, divider_ready_);
    const std::uint32_t divisor = registers_[bank_ + source];
    const std::uint32_t dividend = registers_[bank_ + target];
    std::uint32_t low = divide_fraction_ ? dividend << 16 : dividend;
    std::int64_t rest = divide_fraction_ ? dividend >> 16 : 0;
    std::uint32_t quotient = 0;
    if (divisor != 0 && rest < divisor) {
      const std::uint64_t whole = static_cast<std::uint64_t>(rest) << 32 | low;
      quotient = static_cast<std::uint32_t>(whole / divisor);
      rest = static_cast<std::int64_t>(whole % divisor) - ((quotient & 1) != 0 ? 0 : std::int64_t{divisor});
    } else {
      for (int bit = 0; bit < 32; ++bit) {
        const bool negative = rest < 0;
        rest = static_cast<std::int64_t>((static_cast<std::uint64_t>(rest) << 1) | low >> 31);
        low <<= 1;
        rest += negative ? std::int64_t{divisor} : -std::int64_t{divisor};
        rest = static_cast<std::int64_t>(static_cast<std::uint64_t>(rest) << 31) >> 31; // 33 bits
        quotient = quotient << 1 | (rest < 0 ? 0U : 1U);
      }
    }
    remainder_ = static_cast<std::uint32_t>(rest & 0xFFFFFFFF);
    divided_ = bank_ + target;
    divided_old_ = dividend;
    divider_ready_ = time_ + kTicks;
    set_late(target, quotient, time_ + kTicks + 1);
    ++time_;
  }

  // One row of a matrix in the memory by one in the registers of the second bank, two elements in each.
  void multiply_matrix(unsigned source, unsigned target) {
    const unsigned count = matrix_control_ & 0xF;
    const std::uint32_t step = (matrix_control_ & 0x10) != 0 ? count * 4 : 4;
    std::uint32_t address = kRamStart + matrix_address_;
    std::int64_t sum = 0;
    for (unsigned index = 0; index < count; ++index) {
      const std::uint32_t both = registers_[32 + ((source + index / 2) & 31)];
      sum += signed_product((index & 1) != 0 ? both >> 16 : both, ram_[address >> 2 & (kRamWords - 1)]);
      address += step;
    }
    accumulate(sum);
    time_ += static_cast<int>(count) * 2 + 1;
    logical(target, static_cast<std::uint32_t>(accumulator_ & 0xFFFFFFFF));
  }

  static constexpr std::uint32_t reverse_bits(std::uint32_t value) {
    value = (value >> 1 & 0x55555555) | (value & 0x55555555) << 1;
    value = (value >> 2 & 0x33333333) | (value & 0x33333333) << 2;
    value = (value >> 4 & 0x0F0F0F0F) | (value & 0x0F0F0F0F) << 4;
    return std::rotl(value & 0x00FF00FF, 8) | (std::rotr(value, 8) & 0x00FF00FF);
  }
  // How far a number is from having its highest bit at 23, where a floating one's is.
  static constexpr std::uint32_t normal_shift(std::uint32_t value) {
    return value == 0 ? 0U : static_cast<std::uint32_t>(std::bit_width(value) - 24);
  }

  // The instruction after a jump is always executed, and nothing comes between.
  void jump(std::uint32_t target, int refill) {
    ++time_;
    if (bank_delay_ != 0) {
      choose_bank();
    }
    const std::uint32_t here = pc_;
    if (step_hook_) [[unlikely]] {
      step_hook_(here);
    }
    const std::uint16_t op = fetch(here);
    pc_ += 2;
    // A jump in a jump's place would go to the first's target; nothing does that on purpose.
    if (op >> 10 != 52 && op >> 10 != 53) {
      execute(op, here);
    }
    pc_ = target & 0xFFFFFE;
    if (bank_delay_ != 0) {
      choose_bank();
    }
    time_ += refill;
  }

  void indexed_store(unsigned base, unsigned field, std::uint32_t offset, unsigned data) {
    wait_for(base);
    // Its data isn't guarded against a divide's late result, unless another of its fields names the same register.
    const std::uint32_t index = bank_ + data;
    std::uint32_t value = registers_[index];
    if (divided_ == index && ready_[index] > time_ && base != data && field != data) {
      value = divided_old_;
    } else {
      wait_for(data);
    }
    store(registers_[bank_ + base] + offset, value, 4, true);
  }

  // How the instruction reads the registers, for the scoreboard.
  enum Reads : std::uint8_t { kNothing, kSource, kTarget, kBoth };
  static constexpr std::array<std::uint8_t, 64> kReads = [] {
    std::array<std::uint8_t, 64> reads{};
    for (const unsigned op : {0U, 1U, 4U, 5U, 9U, 10U, 11U, 16U, 17U, 18U, 20U, 21U, 23U, 26U, 28U, 30U}) {
      reads[op] = kBoth;
    }
    for (const unsigned op :
         {2U, 3U, 6U, 7U, 8U, 12U, 13U, 14U, 15U, 22U, 24U, 25U, 27U, 29U, 31U, 32U, 33U, 62U, 63U}) {
      reads[op] = kTarget;
    }
    for (const unsigned op : {34U, 36U, 39U, 40U, 41U, 55U, 56U}) {
      reads[op] = kSource;
    }
    for (const unsigned op : {45U, 46U, 47U}) {
      reads[op] = kBoth;
    }
    reads[42] = kDsp ? kTarget : kSource; // SAT32S, LOADP
    reads[48] = kDsp ? kTarget : kBoth;   // MIRROR, STOREP
    return reads;
  }();

  void execute(std::uint16_t op, std::uint32_t here) {
    const unsigned code = op >> 10U;
    const unsigned source = op >> 5U & 31;
    const unsigned target = op & 31U;
    const std::uint32_t quick = source == 0 ? 32 : source;
    summing_ = code == 18 || code == 20; // what comes next belongs to the sum
    switch (kReads[code]) {
    case kSource:
      wait_for(source);
      break;
    case kTarget:
      wait_for(target);
      break;
    case kBoth:
      wait_for_two(source, target);
      break;
    default:
      break;
    }
    const std::uint32_t a = registers_[bank_ + source];
    const std::uint32_t b = registers_[bank_ + target];
    switch (code) {
    case 0: // ADD
      add(target, b, a, 0);
      break;
    case 1: // ADDC
      wait_for_flags();
      add(target, b, a, flags_ >> 1 & 1);
      break;
    case 2: // ADDQ
      add(target, b, quick, 0);
      break;
    case 3: // ADDQT, which leaves the flags alone
      set_result(target, b + quick);
      break;
    case 4: // SUB
      set_result(target, subtract(b, a, 0));
      break;
    case 5: // SUBC
      wait_for_flags();
      set_result(target, subtract(b, a, flags_ >> 1 & 1));
      break;
    case 6: // SUBQ
      set_result(target, subtract(b, quick, 0));
      break;
    case 7: // SUBQT
      set_result(target, b - quick);
      break;
    case 8: // NEG
      set_result(target, subtract(0, b, 0));
      break;
    case 9: // AND
      logical(target, a & b);
      break;
    case 10: // OR
      logical(target, a | b);
      break;
    case 11: // XOR
      logical(target, a ^ b);
      break;
    case 12: // NOT
      logical(target, ~b);
      break;
    case 13: // BTST
      flags_ = (flags_ & ~kZero) | ((b >> source & 1) != 0 ? 0U : kZero);
      flags_ready_ = time_ + 2;
      ++time_;
      break;
    case 14: // BSET
      logical(target, b | 1U << source);
      break;
    case 15: // BCLR
      logical(target, b & ~(1U << source));
      break;
    case 16: // MULT
      logical(target, (a & 0xFFFF) * (b & 0xFFFF));
      break;
    case 17: // IMULT
      logical(target, static_cast<std::uint32_t>(signed_product(a, b)));
      break;
    case 18: // IMULTN, which begins a sum
      accumulate(signed_product(a, b));
      set_flags_zn(static_cast<std::uint32_t>(signed_product(a, b)));
      ++time_;
      break;
    case 19: // RESMAC
      set_result(target, static_cast<std::uint32_t>(accumulator_ & 0xFFFFFFFF));
      break;
    case 20: // IMACN
      accumulate(accumulator_ + signed_product(a, b));
      ++time_;
      break;
    case 21: // DIV
      divide(source, target);
      break;
    case 22: // ABS
      if (b == 0x80000000) {
        set_flags(b, true);
        set_result(target, b);
      } else {
        const std::uint32_t result = b >> 31 != 0 ? 0U - b : b;
        set_flags(result, b >> 31 != 0);
        set_result(target, result);
      }
      break;
    case 23: // SH
      if (const auto count = static_cast<std::int32_t>(a); count < 0) {
        shifted(target, count <= -32 ? 0 : b << -count, b >> 31 != 0);
      } else {
        shifted(target, count >= 32 ? 0 : b >> count, (b & 1) != 0);
      }
      break;
    case 24: // SHLQ holds 32 less the count
      shifted(target, source == 0 ? 0 : b << (32 - source), b >> 31 != 0);
      break;
    case 25: // SHRQ
      shifted(target, quick == 32 ? 0 : b >> quick, (b & 1) != 0);
      break;
    case 26: // SHA
      if (const auto count = static_cast<std::int32_t>(a); count < 0) {
        shifted(target, count <= -32 ? 0 : b << -count, b >> 31 != 0);
      } else {
        shifted(target, arithmetic(b, static_cast<std::uint32_t>(count)), (b & 1) != 0);
      }
      break;
    case 27: // SHARQ
      shifted(target, arithmetic(b, quick), (b & 1) != 0);
      break;
    case 28: // ROR
      shifted(target, std::rotr(b, static_cast<int>(a & 31)), b >> 31 != 0);
      break;
    case 29: // RORQ
      shifted(target, std::rotr(b, static_cast<int>(quick & 31)), b >> 31 != 0);
      break;
    case 30: // CMP
      subtract(b, a, 0);
      ++time_;
      break;
    case 31: // CMPQ
      subtract(b, source | (source >= 16 ? 0xFFFFFFE0U : 0U), 0);
      ++time_;
      break;
    case 32:
      if constexpr (kDsp) { // SUBQMOD
        const std::uint32_t result = subtract(b, quick, 0);
        set_result(target, (result & ~modulo_) | (b & modulo_));
      } else { // SAT8
        saturate(target, 0, 0xFF);
      }
      break;
    case 33:
      if constexpr (kDsp) { // SAT16S
        saturate(target, -0x8000, 0x7FFF);
      } else { // SAT16
        saturate(target, 0, 0xFFFF);
      }
      break;
    case 34: // MOVE
      set_moved(target, a);
      break;
    case 35: // MOVEQ
      set_moved(target, source);
      break;
    case 36: // MOVETA
      registers_[(bank_ ^ 32U) + target] = a;
      ready_[(bank_ ^ 32U) + target] = time_ + 2;
      time_ += 2;
      break;
    case 37: { // MOVEFA
      const std::uint32_t other = (bank_ ^ 32U) + source;
      time_ = std::max(time_, ready_[other]) + 1;
      set_result(target, registers_[other]);
      break;
    }
    case 38: { // MOVEI, the low half first
      const std::uint32_t low = fetch(pc_);
      const std::uint32_t high = fetch(pc_ + 2);
      pc_ += 4;
      time_ += 2;
      set_moved(target, high << 16 | low);
      break;
    }
    case 39: // LOADB
      load(a, target, 1, false);
      break;
    case 40: // LOADW
      load(a, target, 2, false);
      break;
    case 41: // LOAD
      load(a, target, 4, false);
      break;
    case 42:
      if constexpr (kDsp) { // SAT32S
        const std::int64_t over = accumulator_ >> 32;
        logical(target, over < -1 ? 0x80000000U : over > 0 ? 0x7FFFFFFFU : b);
      } else { // LOADP
        load(a, target, 8, false);
      }
      break;
    case 43: // LOAD (R14+n)
    case 44: // LOAD (R15+n)
      wait_for(code - 29);
      load(registers_[bank_ + code - 29] + quick * 4, target, 4, true);
      break;
    case 45: // STOREB
      store(a, b, 1, false);
      break;
    case 46: // STOREW
      store(a, b, 2, false);
      break;
    case 47: // STORE
      store(a, b, 4, false);
      break;
    case 48:
      if constexpr (kDsp) { // MIRROR
        logical(target, reverse_bits(b));
      } else { // STOREP
        store(a, b, 8, false);
      }
      break;
    case 49: // STORE (R14+n)
    case 50: // STORE (R15+n)
      indexed_store(code - 35, source, quick * 4, target);
      break;
    case 51: // MOVE PC
      set_result(target, here);
      break;
    case 52: // JUMP
      wait_for(source);
      if (target != 0) {
        wait_for_flags();
      }
      if (condition(target)) {
        jump(registers_[bank_ + source], 2);
      } else {
        ++time_;
      }
      break;
    case 53: // JR
      if (target != 0) {
        wait_for_flags();
      }
      if (condition(target)) {
        jump(pc_ + ((source ^ 16) - 16) * 2, 3);
      } else {
        ++time_;
      }
      break;
    case 54: // MMULT
      multiply_matrix(source, target);
      break;
    case 55: { // MTOI
      const std::uint32_t mantissa = (a & 0x7FFFFF) | 0x800000;
      logical(target, a >> 31 != 0 ? 0U - mantissa : mantissa);
      break;
    }
    case 56: // NORMI
      logical(target, normal_shift(a));
      break;
    case 58: // LOAD (R14+Rn)
    case 59: // LOAD (R15+Rn)
      wait_for_two(source, code - 44);
      load(registers_[bank_ + code - 44] + registers_[bank_ + source], target, 4, true);
      break;
    case 60: // STORE (R14+Rn)
    case 61: // STORE (R15+Rn)
      wait_for(source);
      indexed_store(code - 46, source, registers_[bank_ + source], target);
      break;
    case 62: // SAT24
      if constexpr (kDsp) {
        ++time_;
      } else {
        saturate(target, 0, 0xFFFFFF);
      }
      break;
    case 63:
      if constexpr (kDsp) { // ADDQMOD
        const std::uint32_t result = b + quick;
        set_flags(result, result < b);
        set_result(target, (result & ~modulo_) | (b & modulo_));
      } else if (source == 0) { // PACK
        set_result(target, (b >> 10 & 0xF000) | (b >> 5 & 0x0F00) | (b & 0xFF));
      } else { // UNPACK
        set_result(target, (b & 0xF000) << 10 | (b & 0x0F00) << 5 | (b & 0xFF));
      }
      break;
    default: // NOP
      ++time_;
      break;
    }
  }
  static constexpr std::uint32_t arithmetic(std::uint32_t value, std::uint32_t count) {
    return static_cast<std::uint32_t>(static_cast<std::int32_t>(value) >> std::min(count, 31U));
  }

  Link& link_;
  std::array<std::uint32_t, 64> registers_{};
  std::array<std::uint32_t, kRamWords> ram_{};
  std::array<std::int64_t, 64> ready_{};
  std::array<WriteBack, 2> write_backs_{};
  std::int64_t time_ = 0;
  std::int64_t flags_ready_ = 0;
  std::int64_t memory_ready_ = 0;
  std::int64_t gate_ready_ = 0;
  std::int64_t divider_ready_ = 0;
  std::int64_t accumulator_ = 0;
  std::uint32_t pc_ = kRamStart;
  std::uint32_t flags_ = 0;
  std::uint32_t bank_ = 0;
  std::uint32_t matrix_control_ = 0;
  std::uint32_t matrix_address_ = 0;
  std::uint32_t modulo_ = 0xFFFFFFFF;
  std::uint32_t high_data_ = 0;
  std::uint32_t remainder_ = 0;
  std::uint32_t divided_ = kNone; // the last divide's target, and what was in it
  std::uint32_t divided_old_ = 0;
  std::uint8_t bank_delay_ = 0;
  std::uint8_t enabled_ = 0;
  std::uint8_t latched_ = 0;
  bool masked_ = false;
  bool page_ = false;
  bool go_ = false;
  bool single_step_ = false;
  bool single_go_ = false;
  bool divide_fraction_ = false;
  bool summing_ = false;
  std::function<void(std::uint32_t)> step_hook_;

  // For the loops that wait; not in the state, as a loop is found again.
  Moment before_{};                                    // a round before, or where the rounds begin that are passed over
  std::array<std::uint32_t, 64> each_round_{};         // what is added to the registers
  std::array<std::uint8_t, kLongestRound + 1> ends_{}; // the end of the instruction at each clock of a round
  std::int64_t period_ = 1;
  std::int64_t anchor_time_ = 0;
  std::uint32_t anchor_ = kNowhere;
  std::uint32_t deeds_ = 0, anchor_deeds_ = 0; // writes, and all that may not be repeated or left out
  int rounds_ = 0;
  bool waits_ = false;
};

} // namespace vitrine::devices
