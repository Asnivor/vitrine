// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/z80/z80.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <type_traits>

namespace vitrine::cores {

// Loader acceleration for a Z80 machine whose loaders wait in short loops: while a tape plays, whole passes of the
// loop at the program counter that can't see the next edge are taken out of the tape instead of being run. Every
// pass left is run by the CPU, so what the loader reads, and when, is what it would have been in real time.
//
// Loops that wait for an edge are known by their code. Plain delay loops (DEC A or DJNZ onto itself) are everywhere,
// so they are cut short only for a while after such a wait: a monitor blinking its cursor must not wind the tape on.
class Z80TapeSkip {
public:
  // A loop that polls the cassette input: its bytes, from the first to the jump back, and the T-states and opcode
  // fetches of one pass. A loop that times the wait counts its passes in a register (`counter`, its index in
  // Cpu::Regs), by `step` a pass; with `ends_at_zero` its reaching zero ends the wait too. One that ends in a JP to its
  // own start leaves the address out of `code` and sets `absolute`.
  struct PollLoop {
    std::span<const std::uint8_t> code;
    int cycles;
    int fetches;
    int counter = -1;
    bool absolute = false;
    int step = 1;
    std::size_t look = 0; // where in `code` the IN is, if it doesn't come first
    bool ends_at_zero = false; // `step` is then 1 or -1
    int second = -1;           // another register that counts down by one a pass
  };

  // `window` is how long after a wait for an edge the delay loops still belong to the loader, in ticks of the clock.
  // `absolute_delays`: the loader's delays are DEC A and a JP back to it. `waits`: the T-states the machine adds to
  // every access to its memory, which the loops' own cycles already count.
  Z80TapeSkip(std::span<const PollLoop> loops, std::int64_t window, bool absolute_delays = false, int waits = 0)
      : loops_(loops), window_(window), absolute_delays_(absolute_delays), waits_(waits) {}

  // The machine's clock, which times the deck: now, and how many of its ticks a T-state is (where the CPU's clock
  // doesn't divide it, `ticks_per_cycle` for every `cycles`).
  struct Clock {
    std::int64_t now;
    int ticks_per_cycle = 1;
    int cycles = 1;

    [[nodiscard]] std::int64_t ticks(std::int64_t t_states) const { return t_states * ticks_per_cycle / cycles; }
  };

  // At the start of each instruction at `pc`, with the tape playing. `peek` reads memory without side effects.
  template <class Cpu, class Peek>
  void at_instruction(Cpu& cpu, devices::TapeDeck& deck, Clock clock, std::uint16_t pc, const Peek& peek) {
    const std::uint8_t opcode = peek(pc);
    const std::uint16_t previous = previous_;
    previous_ = pc;
    looking_ = false;
    for (const PollLoop& loop : loops_) {
      if (loop.code[0] == opcode && matches(loop, pc, peek)) {
        loading_until_ = clock.now + window_;
        looking_ = loop.look == 0;
        // Only a loop that has just come round is waiting: the first look may already end it. An edge it has not seen
        // yet, because it came after the last look, ends the wait by itself.
        const std::size_t jump = loop.code.size() - (loop.absolute ? 1 : 2);
        if (previous == add(pc, jump) && deck.ear_bit(clock.now) == seen_) {
          std::int64_t passes = passes_before_edge(deck, clock, loop.cycles);
          if (loop.ends_at_zero) {
            const int counter = cpu.Regs[static_cast<std::size_t>(loop.counter)];
            const int left = (loop.step > 0 ? 255 - counter : counter + 255) & 0xFF; // the passes that jump back
            passes = std::min<std::int64_t>(passes, left);
          }
          skip(cpu, deck, clock, passes, loop.cycles, loop.fetches);
          if (loop.counter >= 0) {
            auto& counter = cpu.Regs[static_cast<std::size_t>(loop.counter)];
            counter = static_cast<std::remove_reference_t<decltype(counter)>>((counter + passes * loop.step) & 0xFF);
          }
          if (loop.second >= 0) {
            auto& counter = cpu.Regs[static_cast<std::size_t>(loop.second)];
            counter = static_cast<std::remove_reference_t<decltype(counter)>>((counter - passes) & 0xFF);
          }
        }
        return;
      }
      if (loop.look > 0 && loop.code[loop.look] == opcode && matches(loop, add(pc, 0 - loop.look), peek)) {
        looking_ = true;
        return;
      }
    }
    if (clock.now >= loading_until_) {
      return;
    }
    delay_loop(cpu, deck, clock, pc, peek);
  }

  // The delay loops alone, for a machine that knows by other means that it is loading: one whose tape input
  // interrupts, so that no loop of its loader looks at it.
  template <class Cpu, class Peek>
  void delay_loop(Cpu& cpu, devices::TapeDeck& deck, Clock clock, std::uint16_t pc, const Peek& peek) const {
    const std::uint8_t opcode = peek(pc);
    if (opcode == kDecrementA && peek(add(pc, 1)) == kJumpNotZero && peek(add(pc, 2)) == kBackThree) {
      run_down(cpu, deck, clock, cpu.Regs[Cpu::A], kDelayACycles + 3 * waits_, 2);
      return;
    }
    if (absolute_delays_ && opcode == kDecrementA && peek(add(pc, 1)) == kJumpAbsoluteNotZero &&
        (peek(add(pc, 2)) | (peek(add(pc, 3)) << 8)) == pc) {
      run_down(cpu, deck, clock, cpu.Regs[Cpu::A], kDelayAbsoluteCycles + 4 * waits_, 2);
      return;
    }
    if (opcode == kDjnz && peek(add(pc, 1)) == kBackTwo) {
      run_down(cpu, deck, clock, cpu.Regs[Cpu::B], kDelayBCycles + 2 * waits_, 1);
      return;
    }
  }

  // The level the machine's program just read from the tape. Only a loop's own look counts: an interrupt's routine may
  // read the same port for something else.
  void seen(bool level) { seen_ = looking_ ? level : seen_; }

  // A wait for an edge was seen less than a window ago.
  [[nodiscard]] bool loading(std::int64_t now) const { return now < loading_until_; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("tape_skip", 1, [&] {
      archive.sync("loading_until", loading_until_);
      archive.sync("seen", seen_);
      archive.sync("previous", previous_);
      archive.sync("looking", looking_);
    });
  }

private:
  static constexpr std::uint8_t kDecrementA = 0x3D;
  static constexpr std::uint8_t kJumpNotZero = 0x20;
  static constexpr std::uint8_t kBackThree = 0xFD;
  static constexpr std::uint8_t kJumpAbsoluteNotZero = 0xC2;
  static constexpr std::uint8_t kDjnz = 0x10;
  static constexpr std::uint8_t kBackTwo = 0xFE;
  static constexpr int kDelayACycles = 16;        // DEC A; JR NZ,$-1
  static constexpr int kDelayAbsoluteCycles = 14; // DEC A; JP NZ,$-1
  static constexpr int kDelayBCycles = 13;        // DJNZ $

  static std::uint16_t add(std::uint16_t address, std::size_t offset) {
    return static_cast<std::uint16_t>(address + offset);
  }

  template <class Peek>
  static bool matches(const PollLoop& loop, std::uint16_t pc, const Peek& peek) {
    for (std::size_t index = 0; index < loop.code.size(); ++index) {
      if (peek(add(pc, index)) != loop.code[index]) {
        return false;
      }
    }
    const std::size_t size = loop.code.size();
    return !loop.absolute || (peek(add(pc, size)) | (peek(add(pc, size + 1)) << 8)) == pc;
  }

  // Whole passes that end before the next edge arrives.
  static std::int64_t passes_before_edge(devices::TapeDeck& deck, Clock clock, int cycles) {
    const std::int64_t edge = deck.cycles_to_next_edge(clock.now);
    if (edge <= 0) {
      return 0;
    }
    return (edge - 1) * clock.cycles / (static_cast<std::int64_t>(cycles) * clock.ticks_per_cycle);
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
    deck.advance(clock.now, clock.ticks(passes * cycles));
    auto& refresh = cpu.Regs[Cpu::R];
    refresh = static_cast<std::uint8_t>((refresh & 0x80) | ((refresh + passes * fetches) & 0x7F));
  }

  std::span<const PollLoop> loops_;
  std::int64_t window_;
  bool absolute_delays_;
  int waits_;
  std::int64_t loading_until_ = 0;
  bool looking_ = false;       // the instruction is a loop's look at the tape
  std::uint16_t previous_ = 0; // the instruction before it
  bool seen_ = false;
};

} // namespace vitrine::cores
