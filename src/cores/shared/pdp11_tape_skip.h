// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/deck/tape_deck.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores {

// Loader acceleration for a machine with a PDP-11 processor, on the same idea as I8080TapeSkip: a loop that waits for
// the tape is one whose reads of the tape find the registers as they were at the read before, apart from one that
// counts the passes. All the passes that end before the next edge are taken out of the tape at once and added to the
// count. Every pass left is run by the processor, so what the loader reads, and when, is what it would have been in
// real time.
//
// The delays between the waits (a SOB onto itself) are cut the same way for a while after a wait.
class Pdp11TapeSkip {
public:
  // `window` is how long after a wait the delay loops still belong to the loader, in the machine's clocks.
  explicit Pdp11TapeSkip(std::int64_t window) : window_(window) {}

  // At each read of the tape's level, before it is sampled, with the tape playing. `now` times the deck.
  template <class Cpu>
  void at_read(Cpu& cpu, devices::TapeDeck& deck, std::int64_t now) {
    Registers registers{};
    for (std::size_t index = 0; index < kRegisters; ++index) {
      registers[index] = cpu.register_value(static_cast<int>(index));
    }
    const bool level = deck.ear_bit(now);
    const std::int64_t period = now - read_at_;
    const bool same_place = registers[Cpu::kProgramCounter] == registers_[Cpu::kProgramCounter] &&
                            level == level_ && cpu.psw() == psw_ && writes_ == last_writes_ && period > 0;
    const Moved moved = same_place ? what_moved(registers) : Moved{};
    if (same_place && moved.known && moved == moved_ && period == period_) {
      loading_until_ = now + window_;
      std::int64_t passes = passes_before_edge(deck, now, period);
      if (moved.step != 0) {
        passes = std::min(passes, passes_before_flags_change(registers[moved.index], moved.step));
      }
      if (passes > 0) {
        deck.advance(now, passes * period);
        registers[moved.index] = static_cast<std::uint16_t>(registers[moved.index] + moved.step * passes);
        cpu.set_register(static_cast<int>(moved.index), registers[moved.index]);
      }
    }
    registers_ = registers;
    psw_ = cpu.psw();
    level_ = level;
    moved_ = moved;
    period_ = period;
    read_at_ = now;
    last_writes_ = writes_;
    writes_ = 0;
  }

  // The program wrote to memory or a device.
  void wrote(std::uint16_t address, std::uint16_t value) {
    constexpr std::uint64_t kPrime = 0x100000001B3; // FNV-1a's
    writes_ = (writes_ ^ (0x100000000u | (static_cast<std::uint64_t>(address) << 16) | value)) * kPrime;
  }

  // Before each instruction, with the tape playing. `code` is the instruction at `pc`.
  template <class Cpu>
  void at_instruction(Cpu& cpu, devices::TapeDeck& deck, std::int64_t now, std::uint16_t pc, std::uint16_t code) {
    if (now >= loading_until_ || (code & kSobMask) != kSobOntoItself) {
      delay_at_ = 0;
      return;
    }
    const std::int64_t period = delay_at_ != 0 && delay_pc_ == pc ? now - delay_at_ : 0;
    if (period > 0 && period == delay_period_) {
      const int counter = (code >> 6) & 7;
      const std::uint16_t left = cpu.register_value(counter);
      const std::int64_t jumps_back = (left + 0xFFFF) & 0xFFFF; // 0 counts as 65536
      const std::int64_t passes = std::min(jumps_back, passes_before_edge(deck, now, period));
      if (passes > 0) {
        cpu.set_register(counter, static_cast<std::uint16_t>(left - passes));
        deck.advance(now, passes * period);
      }
    }
    delay_period_ = period;
    delay_pc_ = pc;
    delay_at_ = now;
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("pdp11_tape_skip", 1, [&] {
      archive.sync("loading_until", loading_until_);
      archive.sync("read_at", read_at_);
      archive.sync("period", period_);
      archive.sync_array("registers", std::span(registers_));
      archive.sync("psw", psw_);
      archive.sync("level", level_);
      archive.sync("writes", writes_);
      archive.sync("last_writes", last_writes_);
      archive.sync("moved_known", moved_.known);
      archive.sync("moved_index", moved_.index);
      archive.sync("moved_step", moved_.step);
      archive.sync("delay_at", delay_at_);
      archive.sync("delay_period", delay_period_);
      archive.sync("delay_pc", delay_pc_);
    });
  }

private:
  static constexpr std::size_t kRegisters = 8;
  static constexpr std::uint16_t kSobMask = 0177077;
  static constexpr std::uint16_t kSobOntoItself = 0077001;
  using Registers = std::array<std::uint16_t, kRegisters>;

  // The one register that a pass of a loop changed, and by how much.
  struct Moved {
    bool known = false; // nothing else changed
    std::uint8_t index = 0;
    std::int8_t step = 0;
    bool operator==(const Moved&) const = default;
  };

  [[nodiscard]] Moved what_moved(const Registers& registers) const {
    Moved moved{.known = true};
    for (std::size_t index = 0; index < kRegisters; ++index) {
      const auto step = static_cast<std::int16_t>(registers[index] - registers_[index]);
      if (step == 0) {
        continue;
      }
      if (moved.step != 0 || step < -2 || step > 2) {
        return {};
      }
      moved.index = static_cast<std::uint8_t>(index);
      moved.step = static_cast<std::int8_t>(step);
    }
    return moved;
  }

  // How often the count can move without reaching zero or changing its sign, which the flags would show.
  [[nodiscard]] static std::int64_t passes_before_flags_change(std::uint16_t value, int step) {
    constexpr int kHalf = 0x8000;
    const int within = value % kHalf;
    return step > 0 ? (kHalf - 1 - within) / step : std::max(0, within - 1) / -step;
  }

  // Whole passes that end before the next edge arrives.
  static std::int64_t passes_before_edge(devices::TapeDeck& deck, std::int64_t now, std::int64_t period) {
    const std::int64_t edge = deck.cycles_to_next_edge(now);
    return edge > 0 ? (edge - 1) / period : 0;
  }

  std::int64_t window_;
  std::int64_t loading_until_ = 0;
  std::int64_t read_at_ = 0;
  std::int64_t period_ = 0;
  Registers registers_{};
  std::uint16_t psw_ = 0;
  Moved moved_;
  bool level_ = false;
  std::uint64_t writes_ = 0;      // a digest of what the program wrote since the last read
  std::uint64_t last_writes_ = 0; // and between the two reads before
  std::int64_t delay_at_ = 0;     // when the last pass of a delay began, or 0
  std::int64_t delay_period_ = 0;
  std::uint16_t delay_pc_ = 0;
};

} // namespace vitrine::cores
