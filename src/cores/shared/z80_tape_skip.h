// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/z80/z80.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <cstdint>
#include <span>

namespace vitrine::cores {

// Loader acceleration for a Z80 machine whose loaders wait in short loops: while a tape plays, whole passes of the
// loop at the program counter that can't see the next edge are taken out of the tape instead of being run. Every
// pass left is run by the CPU, so what the loader reads, and when, is what it would have been in real time.
//
// Loops that wait for an edge are known by their code. Plain delay loops (DEC A or DJNZ onto itself) are everywhere,
// so they are cut short only for a while after such a wait: a monitor blinking its cursor must not wind the tape on.
class Z80TapeSkip {
public:
  // A loop that polls the cassette input: its bytes, from the IN to the jump back, and the T-states and opcode
  // fetches of one pass.
  struct PollLoop {
    std::span<const std::uint8_t> code;
    int cycles;
    int fetches;
  };

  // `window` is how long after a wait for an edge the delay loops still belong to the loader, in ticks of the clock.
  Z80TapeSkip(std::span<const PollLoop> loops, std::int64_t window) : loops_(loops), window_(window) {}

  // The machine's clock, which times the deck: now, and how many of its ticks a T-state is.
  struct Clock {
    std::int64_t now;
    int ticks_per_cycle = 1;
  };

  // At the start of each instruction at `pc`, with the tape playing. `peek` reads memory without side effects.
  template <class Cpu, class Peek>
  void at_instruction(Cpu& cpu, devices::TapeDeck& deck, Clock clock, std::uint16_t pc, const Peek& peek) {
    const std::uint8_t opcode = peek(pc);
    for (const PollLoop& loop : loops_) {
      if (loop.code[0] == opcode && matches(loop, pc, peek)) {
        loading_until_ = clock.now + window_;
        // An edge the loop has not seen yet, because it came after the last look, ends the wait by itself.
        if (deck.ear_bit(clock.now) == seen_) {
          skip(cpu, deck, clock, passes_before_edge(deck, clock, loop.cycles), loop.cycles, loop.fetches);
        }
        return;
      }
    }
    if (clock.now >= loading_until_) {
      return;
    }
    if (opcode == kDecrementA && peek(add(pc, 1)) == kJumpNotZero && peek(add(pc, 2)) == kBackThree) {
      run_down(cpu, deck, clock, cpu.Regs[Cpu::A], kDelayACycles, 2);
      return;
    }
    if (opcode == kDjnz && peek(add(pc, 1)) == kBackTwo) {
      run_down(cpu, deck, clock, cpu.Regs[Cpu::B], kDelayBCycles, 1);
      return;
    }
  }

  // The level the machine's program just read from the tape.
  void seen(bool level) { seen_ = level; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("tape_skip", 1, [&] {
      archive.sync("loading_until", loading_until_);
      archive.sync("seen", seen_);
    });
  }

private:
  static constexpr std::uint8_t kDecrementA = 0x3D;
  static constexpr std::uint8_t kJumpNotZero = 0x20;
  static constexpr std::uint8_t kBackThree = 0xFD;
  static constexpr std::uint8_t kDjnz = 0x10;
  static constexpr std::uint8_t kBackTwo = 0xFE;
  static constexpr int kDelayACycles = 16; // DEC A; JR NZ,$-1
  static constexpr int kDelayBCycles = 13; // DJNZ $

  static std::uint16_t add(std::uint16_t address, std::size_t offset) {
    return static_cast<std::uint16_t>(address + offset);
  }

  template <class Peek>
  static bool matches(const PollLoop& loop, std::uint16_t pc, const Peek& peek) {
    for (std::size_t index = 1; index < loop.code.size(); ++index) {
      if (peek(add(pc, index)) != loop.code[index]) {
        return false;
      }
    }
    return true;
  }

  // Whole passes that end before the next edge arrives.
  static std::int64_t passes_before_edge(devices::TapeDeck& deck, Clock clock, int cycles) {
    const std::int64_t edge = deck.cycles_to_next_edge(clock.now);
    return edge > 0 ? (edge - 1) / (cycles * clock.ticks_per_cycle) : 0;
  }

  template <class Cpu, class Register>
  static void run_down(Cpu& cpu, devices::TapeDeck& deck, Clock clock, Register& counter, int cycles, int fetches) {
    const std::int64_t left = ((counter + 255) & 0xFF); // the passes that jump back (0 counts as 256)
    const std::int64_t passes = std::min(left, passes_before_edge(deck, clock, cycles));
    if (passes > 0) {
      counter = static_cast<Register>((counter - passes) & 0xFF);
      skip(cpu, deck, clock, passes, cycles, fetches);
    }
  }

  template <class Cpu>
  static void skip(Cpu& cpu, devices::TapeDeck& deck, Clock clock, std::int64_t passes, int cycles, int fetches) {
    if (passes <= 0) {
      return;
    }
    deck.advance(clock.now, passes * cycles * clock.ticks_per_cycle);
    auto& refresh = cpu.Regs[Cpu::R];
    refresh = static_cast<std::uint8_t>((refresh & 0x80) | ((refresh + passes * fetches) & 0x7F));
  }

  std::span<const PollLoop> loops_;
  std::int64_t window_;
  std::int64_t loading_until_ = 0;
  bool seen_ = false;
};

} // namespace vitrine::cores
