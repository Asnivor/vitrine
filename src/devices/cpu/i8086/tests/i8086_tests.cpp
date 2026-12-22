// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// What the SingleStepTests recordings don't cover: wait states, HOLD, reset, whole programs and savestates.

#include "devices/cpu/i8086/i8086.h"
#include "emu/state_archive.h"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <vector>

namespace vitrine::devices {

namespace {

template <bool kWordBus>
struct Board {
  I808x<Board, kWordBus> cpu{*this};
  std::vector<std::uint8_t> memory = std::vector<std::uint8_t>(1 << 20);
  std::vector<std::uint8_t> ports = std::vector<std::uint8_t>(1 << 16);
  int wait_states = 0;
  int waited = 0;
  int hold_clocks = 0; // until another bus master gives the bus back
  std::uint8_t vector = 0x20;
  int acknowledges = 0;
  int escapes = 0;
  int locks = 0;

  void bus_start(x86::BusCycle, std::uint32_t, bool) { waited = 0; }
  bool ready() { return waited++ >= wait_states; }
  std::uint16_t bus_read(x86::BusCycle kind, std::uint32_t address, bool word) {
    if (kind == x86::BusCycle::kInterruptAcknowledge) {
      ++acknowledges;
      return vector;
    }
    const auto& space = kind == x86::BusCycle::kIoRead ? ports : memory;
    const std::uint32_t low = space[address];
    return static_cast<std::uint16_t>(word ? low | (static_cast<std::uint32_t>(space[address + 1]) << 8) : low);
  }
  void bus_write(x86::BusCycle kind, std::uint32_t address, std::uint16_t value, bool word) {
    auto& space = kind == x86::BusCycle::kIoWrite ? ports : memory;
    space[address] = static_cast<std::uint8_t>(value);
    if (word) {
      space[address + 1] = static_cast<std::uint8_t>(value >> 8);
    }
  }
  void tick() {
    if (hold_clocks > 0 && --hold_clocks == 0) {
      cpu.set_hold(false);
    }
  }
  void lock(bool active) { locks += active ? 1 : 0; }
  void escape(std::uint8_t, std::uint8_t, std::uint32_t) { ++escapes; }

  void load(std::uint32_t address, std::initializer_list<int> bytes) {
    for (const int value : bytes) {
      memory[address++] = static_cast<std::uint8_t>(value);
    }
  }
  void start(std::uint16_t segment, std::uint16_t offset) {
    cpu.segments = {0, segment, 0, 0};
    cpu.regs[cpu.kSp] = 0x1000;
    cpu.start_at(segment, offset);
  }
};

struct Bus8 { static constexpr bool kWord = false; };
struct Bus16 { static constexpr bool kWord = true; };

} // namespace

TEMPLATE_TEST_CASE("8086: reset starts at FFFF:0000", "[devices][x86][i8086]", Bus8, Bus16) {
  Board<TestType::kWord> board;
  board.load(0xFFFF0, {0xEA, 0x00, 0x01, 0x00, 0x20}); // JMP 2000:0100
  board.load(0x20100, {0xB8, 0x34, 0x12});             // MOV AX, 1234h
  board.cpu.power_on();
  board.cpu.step(); // the reset itself
  CHECK(board.cpu.segments[board.cpu.kCs] == 0xFFFF);
  CHECK(board.cpu.ip() == 0);
  board.cpu.step();
  CHECK(board.cpu.segments[board.cpu.kCs] == 0x2000);
  CHECK(board.cpu.ip() == 0x100);
  board.cpu.step();
  CHECK(board.cpu.regs[board.cpu.kAx] == 0x1234);
}

TEMPLATE_TEST_CASE("8086: every bus cycle takes the wait states READY asks for", "[devices][x86][i8086]", Bus8, Bus16) {
  // MOV AL,[1000h] over and over: one memory read and a three-byte fetch each, with the bus never idle.
  const auto clocks = [](int wait_states) {
    Board<TestType::kWord> board;
    for (std::uint32_t i = 0; i < 600; i += 3) {
      board.load(0x10000 + i, {0xA0, 0x00, 0x10});
    }
    board.wait_states = wait_states;
    board.start(0x1000, 0);
    board.cpu.step();
    const std::uint64_t start = board.cpu.cycles();
    for (int i = 0; i < 100; ++i) {
      board.cpu.step();
    }
    return board.cpu.cycles() - start;
  };
  const std::uint64_t none = clocks(0);
  const std::uint64_t one = clocks(1);
  const std::uint64_t four = clocks(4);
  CHECK(one > none);
  CHECK(four > one);
  if constexpr (!TestType::kWord) {
    CHECK(one - none >= 350); // four bus cycles an instruction
    CHECK(one - none <= 400);
  }
}

TEMPLATE_TEST_CASE("8086: HOLD takes the bus between cycles and the EU carries on", "[devices][x86][i8086]", Bus8, Bus16) {
  Board<TestType::kWord> board;
  for (std::uint32_t i = 0; i < 64; ++i) {
    board.memory[0x10000 + i] = 0x40; // INC AX
  }
  board.load(0x10000, {0xF7, 0xE1}); // MUL CX, long enough for the queue to fill
  board.start(0x1000, 0);
  board.cpu.step();
  board.cpu.set_hold(true);
  // The instructions in the queue still run while another master has the bus.
  const int queued = board.cpu.queue_length();
  CHECK(queued > 0);
  const std::uint16_t before = board.cpu.regs[board.cpu.kAx];
  board.cpu.step();
  board.cpu.step();
  CHECK(board.cpu.regs[board.cpu.kAx] == before + 2);
  CHECK(board.cpu.hlda());
  board.cpu.set_hold(false);
  for (int i = 0; i < 10; ++i) {
    board.cpu.step();
  }
  CHECK_FALSE(board.cpu.hlda());
  CHECK(board.cpu.regs[board.cpu.kAx] == before + 12);
}

TEMPLATE_TEST_CASE("8086: INTR is acknowledged twice and ends HLT", "[devices][x86][i8086]", Bus8, Bus16) {
  Board<TestType::kWord> board;
  board.load(0x10000, {0xFB, 0xF4, 0x90});                // STI, HLT, NOP
  board.load(0x20 * 4, {0x00, 0x02, 0x00, 0x30});         // vector 20h: 3000:0200
  board.load(0x30200, {0xCF});                            // IRET
  board.start(0x1000, 0);
  for (int i = 0; i < 50; ++i) {
    board.cpu.step();
  }
  REQUIRE(board.cpu.halted());
  board.cpu.set_intr(true);
  while (board.cpu.halted()) {
    board.cpu.step();
  }
  board.cpu.step(); // the acknowledge
  board.cpu.set_intr(false);
  CHECK(board.acknowledges == 2);
  CHECK(board.cpu.segments[board.cpu.kCs] == 0x3000);
  CHECK(board.cpu.ip() == 0x200);
  CHECK((board.cpu.flags() & x86::kInterrupt) == 0);
  board.cpu.step();
  CHECK(board.cpu.segments[board.cpu.kCs] == 0x1000);
  CHECK(board.cpu.ip() == 2);
  CHECK((board.cpu.flags() & x86::kInterrupt) != 0);
}

TEMPLATE_TEST_CASE("8086: LOCK and ESC reach the bus", "[devices][x86][i8086]", Bus8, Bus16) {
  Board<TestType::kWord> board;
  board.load(0x10000, {0xF0, 0x86, 0x07, 0xD9, 0x07, 0x90, 0x90}); // LOCK XCHG [BX],AL; FLD DWORD [BX]
  board.start(0x1000, 0);
  for (int i = 0; i < 4; ++i) {
    board.cpu.step();
  }
  CHECK(board.locks == 1);
  CHECK(board.escapes == 1);
}

TEMPLATE_TEST_CASE("8086: a state saved between any two steps carries on the same", "[devices][x86][i8086]", Bus8, Bus16) {
  using TestBoard = Board<TestType::kWord>;
  // Memory full of arbitrary code: every kind of instruction, prefixes and interrupts included.
  TestBoard first;
  std::uint32_t seed = 0x1234567;
  for (std::uint8_t& value : first.memory) {
    seed = seed * 1664525 + 1013904223;
    value = static_cast<std::uint8_t>(seed >> 24);
    if (value == 0xF4) {
      value = 0x90; // no HLT, which could be for ever
    }
  }
  first.wait_states = 1;
  first.start(0x1000, 0);
  const auto run = [](TestBoard& board, int from, int to) {
    for (int i = from; i < to; ++i) {
      board.cpu.set_intr((i % 97) == 0);
      board.cpu.set_nmi((i % 1009) < 3);
      board.cpu.set_busy((i % 31) < 5);
      if ((i % 211) == 0) {
        board.cpu.set_hold(true);
        board.hold_clocks = 9;
      }
      board.cpu.step();
    }
  };
  for (int round = 0; round < 40; ++round) {
    const int start = round * 501;
    run(first, start, start + 250);
    std::vector<std::byte> state;
    emu::StateArchive writer = emu::StateArchive::writer(state);
    first.cpu.sync_state(writer);
    TestBoard second;
    second.memory = first.memory;
    second.ports = first.ports;
    second.wait_states = first.wait_states;
    second.waited = first.waited;
    second.hold_clocks = first.hold_clocks;
    emu::StateArchive reader = emu::StateArchive::reader(state);
    second.cpu.sync_state(reader);
    run(first, start + 250, start + 501);
    run(second, start + 250, start + 501);
    CHECK(first.cpu.regs == second.cpu.regs);
    CHECK(first.cpu.segments == second.cpu.segments);
    CHECK(first.cpu.flags() == second.cpu.flags());
    CHECK(first.cpu.ip() == second.cpu.ip());
    REQUIRE(first.cpu.cycles() == second.cpu.cycles());
    REQUIRE(first.memory == second.memory);
  }
}

} // namespace vitrine::devices
