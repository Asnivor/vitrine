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

// Loader acceleration for a CDP1802 machine, whatever loader it runs, on the principle of I8080TapeSkip: a loop whose
// reads of the tape's flag line find the registers as they were at the read before can only go round again until an
// edge comes, so the passes that end before the edge are taken out of the tape. The CPU runs every pass that is left.
//
// Loops that count are known by what moves: D, the low half of one register, or both, by the same step of one each
// pass. The count is brought to what the passes taken out would have made it, and none is taken that would bring it to
// zero or round, where such a loop gives up.
//
// The delays between the waits (SMI 01 and a branch back to it) are cut the same way for a while after a wait.
//
// R(0) is left out of the comparison: it is the DMA pointer, which a refresh moves all the time.
class Cdp1802TapeSkip {
public:
  static constexpr int kClocksPerCycle = 8;
  static constexpr int kDelayClocks = 4 * kClocksPerCycle; // SMI; BNZ

  // `window` is how long after a wait for an edge the delay loops still belong to the loader, in the machine's clock,
  // which is the CPU's.
  explicit Cdp1802TapeSkip(std::int64_t window) : window_(window) {}

  // At each read of the tape's flag, before it is sampled, with the tape playing.
  template <class Cpu>
  void at_read(Cpu& cpu, devices::TapeDeck& deck, std::int64_t now) {
    std::array<std::uint16_t, 16> registers = cpu.R;
    registers[0] = 0;
    const std::uint16_t address = cpu.instruction_address();
    const bool level = deck.ear_bit(now);
    const std::int64_t period = now - read_at_;
    const bool again = address_ == address && p_ == cpu.P && x_ == cpu.X && df_ == cpu.DF && level_ == level &&
                       writes_ == last_writes_ && period > 0;
    Moved moved;
    if (again && what_moved(registers, cpu.D, moved)) {
      if (moved == Moved{}) {
        skip(deck, now, passes_before_edge(deck, now, period), period);
      } else if (moved == moved_) {
        const std::int64_t passes =
            std::min(passes_before_edge(deck, now, period), passes_before_end(registers, cpu.D, moved));
        if (passes > 0) {
          skip(deck, now, passes, period);
          count_on(cpu, registers, moved, passes);
        }
      }
      loading_until_ = now + window_;
    }
    moved_ = moved;
    last_writes_ = writes_;
    writes_ = 0;
    address_ = address;
    p_ = cpu.P;
    x_ = cpu.X;
    d_ = cpu.D;
    df_ = cpu.DF;
    registers_ = registers;
    level_ = level;
    read_at_ = now;
  }

  // The program wrote to memory or a port.
  void wrote(std::uint16_t address, std::uint8_t value) {
    constexpr std::uint64_t kPrime = 0x100000001B3; // FNV-1a's
    writes_ = (writes_ ^ (0x1000000u | (static_cast<std::uint32_t>(address) << 8) | value)) * kPrime;
  }

  // At the start of each instruction at `pc`, with the tape playing. `peek` reads memory without side effects.
  template <class Cpu, class Peek>
  void at_instruction(Cpu& cpu, devices::TapeDeck& deck, std::int64_t now, std::uint16_t pc, const Peek& peek) {
    if (now >= loading_until_) {
      return;
    }
    const auto at = [&](int offset) { return peek(static_cast<std::uint16_t>(pc + offset)); };
    if (at(0) != kSubtractImmediate || at(1) != 1 || at(3) != (pc & 0xFF)) {
      return;
    }
    std::int64_t left = 0; // the passes that branch back
    if (at(2) == kBranchNotZero) {
      left = (cpu.D + 255) & 0xFF; // 0 counts as 256
    } else if (at(2) == kBranchCarry) {
      left = cpu.D;
    }
    const std::int64_t passes = std::min(left, passes_before_edge(deck, now, kDelayClocks));
    if (passes > 0) {
      cpu.D = static_cast<std::uint8_t>(cpu.D - passes);
      cpu.DF = true;
      deck.advance(now, passes * kDelayClocks);
    }
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("cdp1802_tape_skip", 1, [&] {
      archive.sync("loading_until", loading_until_);
      archive.sync("read_at", read_at_);
      archive.sync("address", address_);
      archive.sync("p", p_);
      archive.sync("x", x_);
      archive.sync("d", d_);
      archive.sync("df", df_);
      archive.sync_array("registers", std::span(registers_));
      archive.sync("level", level_);
      archive.sync("writes", writes_);
      archive.sync("last_writes", last_writes_);
      archive.sync("moved_register", moved_.reg);
      archive.sync("moved_register_step", moved_.register_step);
      archive.sync("moved_d_step", moved_.d_step);
    });
  }

private:
  static constexpr std::uint8_t kSubtractImmediate = 0xFF;
  static constexpr std::uint8_t kBranchNotZero = 0x3A;
  static constexpr std::uint8_t kBranchCarry = 0x33;

  // What a pass of a loop changed, and by how much (0: nothing).
  struct Moved {
    std::uint8_t reg = 0;
    std::int8_t register_step = 0;
    std::int8_t d_step = 0;
    bool operator==(const Moved&) const = default;
  };

  // False when more has changed than a count.
  [[nodiscard]] bool what_moved(const std::array<std::uint16_t, 16>& registers, std::uint8_t d, Moved& moved) const {
    const auto one = [](int step) { return step == 1 || step == -1; };
    moved = {};
    const int d_step = static_cast<std::int8_t>(d - d_);
    if (d_step != 0 && !one(d_step)) {
      return false;
    }
    Moved found;
    found.d_step = static_cast<std::int8_t>(d_step);
    for (std::size_t index = 0; index < registers.size(); ++index) {
      const int step = static_cast<std::int16_t>(registers[index] - registers_[index]);
      if (step == 0) {
        continue;
      }
      if (found.register_step != 0 || !one(step) || (d_step != 0 && d_step != step)) {
        return false;
      }
      found.reg = static_cast<std::uint8_t>(index);
      found.register_step = static_cast<std::int8_t>(step);
    }
    moved = found;
    return true;
  }

  [[nodiscard]] static std::int64_t passes_before_end(const std::array<std::uint16_t, 16>& registers, std::uint8_t d,
                                                      const Moved& moved) {
    const auto room = [](int value, int step) { return step > 0 ? 0xFF - value : value - 1; };
    int passes = 0xFF;
    if (moved.d_step != 0) {
      passes = std::min(passes, room(d, moved.d_step));
    }
    if (moved.register_step != 0) {
      passes = std::min(passes, room(registers[moved.reg] & 0xFF, moved.register_step));
    }
    return passes;
  }

  template <class Cpu>
  static void count_on(Cpu& cpu, std::array<std::uint16_t, 16>& registers, const Moved& moved, std::int64_t passes) {
    cpu.D = static_cast<std::uint8_t>(cpu.D + moved.d_step * passes);
    if (moved.register_step != 0) {
      registers[moved.reg] = static_cast<std::uint16_t>(registers[moved.reg] + moved.register_step * passes);
      cpu.R[moved.reg] = registers[moved.reg];
    }
  }

  static void skip(devices::TapeDeck& deck, std::int64_t now, std::int64_t passes, std::int64_t period) {
    if (passes > 0) {
      deck.advance(now, passes * period);
    }
  }

  // Whole passes that end before the next edge arrives.
  static std::int64_t passes_before_edge(devices::TapeDeck& deck, std::int64_t now, std::int64_t clocks) {
    const std::int64_t edge = deck.cycles_to_next_edge(now);
    return edge > 0 ? (edge - 1) / clocks : 0;
  }

  std::int64_t window_;
  std::int64_t loading_until_ = 0;
  // the CPU at the last read
  std::int64_t read_at_ = 0;
  std::uint16_t address_ = 0;
  std::uint8_t p_ = 0;
  std::uint8_t x_ = 0;
  std::uint8_t d_ = 0;
  bool df_ = false;
  std::array<std::uint16_t, 16> registers_{};
  bool level_ = false;
  Moved moved_{};
  std::uint64_t writes_ = 0;      // a digest of what the program wrote since the last read
  std::uint64_t last_writes_ = 0; // and between the two reads before
};

} // namespace vitrine::cores
