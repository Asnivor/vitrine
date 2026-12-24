// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/deck/tape_deck.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>

namespace vitrine::cores {

// Loader acceleration for an 8080 machine, whatever loader it runs: a loop that waits for the tape is one whose reads
// of the tape find the CPU's registers as they were at the read before, with only the same bytes written to the same
// places in between. Its next pass can only be the same again until an edge comes, so all the passes that end before
// the edge are taken out of the tape. Every pass left is run by the CPU, so what the loader reads, and when, is what
// it would have been in real time.
//
// A loop that counts its passes in one register is known by that register and the flags of its INR or DCR being all
// that moves. The count is brought to what the passes taken out would have made it, and none is taken that would bring
// it to zero, where such a loop gives up.
//
// The loaders' delays between the waits (DCR r; JNZ onto itself) are cut the same way, but only for a while after a
// wait: a monitor blinking its cursor must not wind the tape on.
class I8080TapeSkip {
public:
  // `window` is how long after a wait for an edge the delay loops still belong to the loader.
  // `state_length` is a T-state in units of the machine's clock. `delay_states` is one pass of a delay loop; a Z80
  // running the same code takes 14.
  explicit I8080TapeSkip(std::int64_t window, int state_length = 1, int delay_states = kDelayStates)
      : window_(window), state_length_(state_length), delay_cycles_(std::int64_t{delay_states} * state_length) {}

  static constexpr int kDelayStates = 15; // DCR r; JNZ

  // At each read of the tape's level, before it is sampled, with the tape playing. `now` is the machine's clock, which
  // times the deck.
  template <class Cpu>
  void at_read(Cpu& cpu, devices::TapeDeck& deck, std::int64_t now) {
    Registers registers = {cpu.A, cpu.B, cpu.C, cpu.D, cpu.E, cpu.H, cpu.L, cpu.psw()};
    const bool level = deck.ear_bit(now);
    const bool again = pc_ == cpu.PC && sp_ == cpu.SP && level_ == level && writes_ == last_writes_ && now > read_at_;
    const std::int64_t period = now - read_at_;
    if (again && registers == registers_) {
      loading_until_ = now + window_;
      deck_advance(deck, now, passes_before_edge(deck, now, period), period);
      moved_ = Moved{};
    } else if (again) {
      const Moved moved = what_moved(registers);
      if (moved.step != 0 && moved == moved_) {
        loading_until_ = now + window_;
        const std::int64_t passes =
            std::min(passes_before_edge(deck, now, period), passes_before_zero(registers[moved.index], moved.step));
        if (passes > 0) {
          deck_advance(deck, now, passes, period);
          count_on(cpu, registers, moved, passes);
        }
      }
      moved_ = moved;
    } else {
      moved_ = Moved{};
    }
    last_writes_ = writes_;
    writes_ = 0;
    pc_ = cpu.PC;
    sp_ = cpu.SP;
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
    const std::uint8_t opcode = peek(pc);
    if ((opcode & kDecrementMask) != kDecrement || opcode == kDecrementMemory) {
      return;
    }
    const auto at = [&](int offset) { return peek(static_cast<std::uint16_t>(pc + offset)); };
    if (at(1) != kJumpNotZero || at(2) != (pc & 0xFF) || at(3) != (pc >> 8)) {
      return;
    }
    const std::array<std::uint8_t*, 8> registers = {&cpu.B, &cpu.C, &cpu.D, &cpu.E, &cpu.H, &cpu.L, nullptr, &cpu.A};
    std::uint8_t& counter = *registers[(opcode >> 3) & 7];
    const std::int64_t left = (counter + 255) & 0xFF; // the passes that jump back (0 counts as 256)
    const std::int64_t passes = std::min(left, passes_before_edge(deck, now, delay_cycles_));
    if (passes > 0) {
      counter = static_cast<std::uint8_t>(counter - passes);
      deck.advance(now, passes * delay_cycles_);
    }
  }

  // The same for the Radio-86RK's loader and its copies, whose loops pop the PSW as they go, to refresh the RAM: the
  // stack pointer moves in each pass, so at_read can't know them. They are known by their code instead:
  //   wait:  DCR H; JZ ...; POP PSW; IN port; ANI 1; CMP E; JZ wait
  //   delay: POP PSW; DCR B; JNZ delay
  // What the skipped passes pop is overwritten before it is used. For machines whose tape is bit 0 of a port.
  template <class Cpu, class Peek>
  void at_refreshing_instruction(Cpu& cpu, devices::TapeDeck& deck, std::int64_t now, std::uint16_t pc,
                                 const Peek& peek) {
    constexpr std::uint8_t kDecrementH = 0x25;
    constexpr std::uint8_t kPopPsw = 0xF1;
    constexpr std::uint8_t kDecrementB = 0x05;
    const std::uint8_t opcode = peek(pc);
    const auto at = [&](int offset) { return peek(static_cast<std::uint16_t>(pc + offset)); };
    const auto jumps_back = [&](int offset, std::uint8_t jump) {
      return at(offset) == jump && at(offset + 1) == (pc & 0xFF) && at(offset + 2) == (pc >> 8);
    };
    if (opcode == kDecrementH) {
      constexpr std::uint8_t kJumpZero = 0xCA;
      constexpr std::uint8_t kInput = 0xDB;
      constexpr std::uint8_t kAndImmediate = 0xE6;
      constexpr std::uint8_t kCompareE = 0xBB;
      constexpr int kWaitStates = 56;
      if (at(1) != kJumpZero || at(4) != kPopPsw || at(5) != kInput || at(7) != kAndImmediate || at(8) != 1 ||
          at(9) != kCompareE || !jumps_back(10, kJumpZero) || deck.ear_bit(now) != (cpu.E == 1)) {
        return;
      }
      loading_until_ = now + window_;
      const std::int64_t period = std::int64_t{kWaitStates} * state_length_;
      const std::int64_t left = ((cpu.H + 255) & 0xFF); // the passes before the loader gives up (0 counts as 256)
      const std::int64_t passes = std::min(left, passes_before_edge(deck, now, period));
      if (passes > 0) {
        cpu.H = static_cast<std::uint8_t>(cpu.H - passes);
        cpu.SP = static_cast<std::uint16_t>(cpu.SP + 2 * passes);
        deck.advance(now, passes * period);
      }
    } else if (opcode == kPopPsw && now < loading_until_ && at(1) == kDecrementB && jumps_back(2, kJumpNotZero)) {
      constexpr int kPopDelayStates = 25;
      const std::int64_t period = std::int64_t{kPopDelayStates} * state_length_;
      const std::int64_t left = (cpu.B + 255) & 0xFF;
      const std::int64_t passes = std::min(left, passes_before_edge(deck, now, period));
      if (passes > 0) {
        cpu.B = static_cast<std::uint8_t>(cpu.B - passes);
        cpu.SP = static_cast<std::uint16_t>(cpu.SP + 2 * passes);
        deck.advance(now, passes * period);
      }
    }
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("tape_skip", 2, [&] {
      archive.sync("loading_until", loading_until_);
      archive.sync("read_at", read_at_);
      archive.sync("pc", pc_);
      archive.sync("sp", sp_);
      archive.sync_array("registers", std::span(registers_));
      archive.sync("level", level_);
      archive.sync("writes", writes_);
      archive.sync("last_writes", last_writes_);
      archive.sync("moved_index", moved_.index);
      archive.sync("moved_step", moved_.step);
    });
  }

private:
  using Registers = std::array<std::uint8_t, 8>;
  static constexpr std::size_t kPsw = 7;

  // The one register that a pass of a loop changed, and by how much.
  struct Moved {
    std::uint8_t index = 0;
    std::int8_t step = 0; // 1 or -1; 0 for none, or for more than that
    bool operator==(const Moved&) const = default;
  };

  static constexpr std::uint8_t kSign = 0x80;
  static constexpr std::uint8_t kZero = 0x40;
  static constexpr std::uint8_t kHalfCarry = 0x10;
  static constexpr std::uint8_t kParity = 0x04;
  static constexpr std::uint8_t kAlwaysSet = 0x02;
  static constexpr std::uint8_t kCarry = 0x01;
  static constexpr std::uint8_t kDecrementMask = 0xC7;
  static constexpr std::uint8_t kDecrement = 0x05;
  static constexpr std::uint8_t kDecrementMemory = 0x35;
  static constexpr std::uint8_t kJumpNotZero = 0xC2;

  [[nodiscard]] Moved what_moved(const Registers& registers) const {
    Moved moved;
    for (std::size_t index = 0; index < kPsw; ++index) {
      const auto step = static_cast<std::int8_t>(registers[index] - registers_[index]);
      if (step == 0) {
        continue;
      }
      if (moved.step != 0 || (step != 1 && step != -1)) {
        return {};
      }
      moved = {static_cast<std::uint8_t>(index), step};
    }
    const std::uint8_t carry = registers[kPsw] & kCarry;
    const bool counted = moved.step != 0 && (registers_[kPsw] & kCarry) == carry &&
                         registers[kPsw] == (flags_of(registers[moved.index], moved.step) | carry);
    return counted || registers[kPsw] == registers_[kPsw] ? moved : Moved{};
  }

  // The flags INR or DCR leaves with a result, without the carry, which they don't touch.
  [[nodiscard]] static std::uint8_t flags_of(std::uint8_t value, int step) {
    const bool half = step > 0 ? (value & 0x0F) == 0 : (value & 0x0F) != 0x0F;
    return static_cast<std::uint8_t>((value & kSign) | (value == 0 ? kZero : 0) | (half ? kHalfCarry : 0) |
                                     (std::popcount(value) % 2 == 0 ? kParity : 0) | kAlwaysSet);
  }

  [[nodiscard]] static std::int64_t passes_before_zero(std::uint8_t value, int step) {
    return step > 0 ? 255 - value : value - 1;
  }

  template <class Cpu>
  static void count_on(Cpu& cpu, Registers& registers, Moved moved, std::int64_t passes) {
    const std::array<std::uint8_t*, kPsw> places = {&cpu.A, &cpu.B, &cpu.C, &cpu.D, &cpu.E, &cpu.H, &cpu.L};
    std::uint8_t& value = registers[moved.index];
    const bool flags_count = registers[kPsw] == (flags_of(value, moved.step) | (registers[kPsw] & kCarry));
    value = static_cast<std::uint8_t>(value + moved.step * passes);
    *places[moved.index] = value;
    if (flags_count) {
      registers[kPsw] = static_cast<std::uint8_t>(flags_of(value, moved.step) | (registers[kPsw] & kCarry));
      cpu.SF = (registers[kPsw] & kSign) != 0;
      cpu.ZF = (registers[kPsw] & kZero) != 0;
      cpu.HF = (registers[kPsw] & kHalfCarry) != 0;
      cpu.PF = (registers[kPsw] & kParity) != 0;
    }
  }

  static void deck_advance(devices::TapeDeck& deck, std::int64_t now, std::int64_t passes, std::int64_t period) {
    if (passes > 0) {
      deck.advance(now, passes * period);
    }
  }

  // Whole passes that end before the next edge arrives.
  static std::int64_t passes_before_edge(devices::TapeDeck& deck, std::int64_t now, std::int64_t cycles) {
    const std::int64_t edge = deck.cycles_to_next_edge(now);
    return edge > 0 ? (edge - 1) / cycles : 0;
  }

  std::int64_t window_;
  std::int64_t state_length_;
  std::int64_t delay_cycles_;
  std::int64_t loading_until_ = 0;
  std::int64_t read_at_ = 0;
  std::uint16_t pc_ = 0;
  std::uint16_t sp_ = 0;
  Registers registers_{};
  Moved moved_{};
  bool level_ = false;
  std::uint64_t writes_ = 0;      // a digest of what the program wrote since the last read
  std::uint64_t last_writes_ = 0; // and between the two reads before
};

} // namespace vitrine::cores
