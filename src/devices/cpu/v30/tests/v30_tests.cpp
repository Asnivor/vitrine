// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// What the SingleStepTests recordings of the V20 don't cover: reset, interrupts, HOLD, 8080 mode (against cpu/i8080),
// and savestates.

#include "devices/cpu/i8080/i8080.h"
#include "devices/cpu/v30/v30.h"
#include "devices/cpu/x86/tests/board_808x.h"
#include "emu/state_archive.h"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <vector>

namespace vitrine::devices {

namespace {

struct Bus8 {
  static constexpr bool kWord = false;
  using Board = x86_tests::Board808x<V20>;
};
struct Bus16 {
  static constexpr bool kWord = true;
  using Board = x86_tests::Board808x<V30>;
};

// Runs BRKEM 40h from 1000:FF00, with the 8080 code at 1000:0000.
template <class Board>
void enter_8080_mode(Board& board) {
  board.load(0x1FF00, {0x0F, 0xFF, 0x40});
  board.load(0x40 * 4, {0x00, 0x00, 0x00, 0x10});
  board.start(0x1000, 0xFF00);
  board.cpu.step();
}

struct Bus8080 {
  std::vector<std::uint8_t> memory = std::vector<std::uint8_t>(0x10000);
  std::uint8_t fetch(std::uint16_t address) { return memory[address]; }
  std::uint8_t read(std::uint16_t address) { return memory[address]; }
  void write(std::uint16_t address, std::uint8_t value) { memory[address] = value; }
  std::uint8_t input(std::uint8_t port) { return static_cast<std::uint8_t>(port * 3); }
  void output(std::uint8_t, std::uint8_t) {}
  void instruction_start(std::uint16_t, bool) {}
};

} // namespace

TEMPLATE_TEST_CASE("V30: reset starts at FFFF:0000", "[devices][x86][v30]", Bus8, Bus16) {
  typename TestType::Board board;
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

TEMPLATE_TEST_CASE("V30: HOLD takes the bus between cycles and the EU carries on", "[devices][x86][v30]", Bus8, Bus16) {
  typename TestType::Board board;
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

TEMPLATE_TEST_CASE("V30: INTR is acknowledged twice and ends HLT", "[devices][x86][v30]", Bus8, Bus16) {
  typename TestType::Board board;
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

TEMPLATE_TEST_CASE("V30: 8080 mode, BRKEM to RETEM", "[devices][x86][v30]", Bus8, Bus16) {
  typename TestType::Board board;
  board.load(0x10000, {0x31, 0x00, 0x80,         // LXI SP,8000h
                       0x3E, 0x12, 0x06, 0x30,   // MVI A,12h; MVI B,30h
                       0x80, 0xF5,               // ADD B; PUSH PSW
                       0xED, 0xED, 0x41,         // CALLN 41h
                       0xED, 0xFD});             // RETEM
  board.load(0x41 * 4, {0x00, 0x02, 0x00, 0x20}); // a native routine at 2000:0200
  board.load(0x20200, {0x40, 0xCF});              // INC AX, RETI
  enter_8080_mode(board);
  CHECK_FALSE(board.cpu.native_mode());
  CHECK(board.cpu.segments[board.cpu.kCs] == 0x1000);
  CHECK(board.cpu.ip() == 0);
  for (int i = 0; i < 5; ++i) {
    board.cpu.step();
  }
  CHECK(board.cpu.regs[board.cpu.kBp] == 0x7FFE);
  CHECK(board.memory[0x7FFF] == 0x42); // A is PSW's high byte
  board.cpu.step();                    // CALLN
  CHECK(board.cpu.native_mode());
  CHECK(board.cpu.segments[board.cpu.kCs] == 0x2000);
  board.cpu.step();
  board.cpu.step(); // RETI takes MD back from the stack
  CHECK_FALSE(board.cpu.native_mode());
  CHECK(board.cpu.ip() == 12);
  CHECK((board.cpu.regs[board.cpu.kAx] & 0xFF) == 0x43);
  board.cpu.step(); // RETEM
  CHECK(board.cpu.native_mode());
  CHECK(board.cpu.segments[board.cpu.kCs] == 0x1000);
  CHECK(board.cpu.ip() == 0xFF03);
  CHECK(board.cpu.regs[board.cpu.kSp] == 0x1000);
}

TEMPLATE_TEST_CASE("V30: an interrupt in 8080 mode runs a native routine and comes back", "[devices][x86][v30]", Bus8,
                   Bus16) {
  typename TestType::Board board;
  board.load(0x10000, {0xFB, 0x00, 0x00, 0x00, 0x00});    // EI, NOPs
  board.load(0x20 * 4, {0x00, 0x02, 0x00, 0x20});
  board.load(0x20200, {0xCF});
  enter_8080_mode(board);
  board.cpu.step();
  board.cpu.set_intr(true);
  while (board.acknowledges == 0) {
    board.cpu.step();
  }
  board.cpu.set_intr(false);
  CHECK(board.cpu.native_mode());
  CHECK(board.cpu.segments[board.cpu.kCs] == 0x2000);
  board.cpu.step();
  CHECK_FALSE(board.cpu.native_mode());
  CHECK(board.cpu.segments[board.cpu.kCs] == 0x1000);
  CHECK(board.cpu.ip() < 5);
}

// Every documented 8080 opcode but HLT and the interrupt switches, from random states, against the 8080 itself. The
// V30 keeps the 8086's AC: a borrow after a subtraction, where the 8080 has the opposite, 0 after ANA and ANI, and
// "adjusted" after DAA.
TEMPLATE_TEST_CASE("V30: 8080 mode does what an 8080 does", "[devices][x86][v30]", Bus8, Bus16) {
  typename TestType::Board board;
  Bus8080 bus;
  I8080<Bus8080> reference(bus);
  auto& cpu = board.cpu;
  std::uint32_t seed = 1;
  const auto random = [&seed] {
    seed = seed * 1664525 + 1013904223;
    return static_cast<std::uint16_t>(seed >> 16);
  };
  enter_8080_mode(board);
  cpu.segments[cpu.kDs] = 0x1000;
  for (std::size_t i = 0; i < bus.memory.size(); ++i) {
    bus.memory[i] = static_cast<std::uint8_t>(random());
    board.memory[0x10000 + i] = bus.memory[i];
  }
  for (int opcode = 0; opcode < 0x100; ++opcode) {
    if ((opcode & 0xC7) == 0 || opcode == 0x76 || opcode == 0xF3 || opcode == 0xFB || opcode == 0xCB ||
        opcode == 0xD9 || opcode == 0xDD || opcode == 0xED || opcode == 0xFD) {
      continue;
    }
    for (int port = 0; port < 0x100; ++port) { // OUT has changed some
      board.ports[static_cast<std::size_t>(port)] = static_cast<std::uint8_t>(port * 3);
    }
    for (int round = 0; round < 50; ++round) {
      const std::uint16_t pc = random();
      const auto store = [&](std::uint16_t address, int value) {
        bus.memory[address] = static_cast<std::uint8_t>(value);
        board.memory[0x10000U + address] = static_cast<std::uint8_t>(value);
      };
      store(pc, opcode);
      std::uint16_t psw = random();
      if (opcode == 0x27 && (psw & 0x10) != 0) {
        // With AC set and a digit over 9, which no addition gives, NEC's DAA has the 8086's limits.
        psw &= 0xF7FF;
      }
      reference.PC = pc;
      reference.A = static_cast<std::uint8_t>(psw >> 8);
      reference.SF = (psw & 0x80) != 0;
      reference.ZF = (psw & 0x40) != 0;
      reference.HF = (psw & 0x10) != 0;
      reference.PF = (psw & 0x04) != 0;
      reference.CF = (psw & 0x01) != 0;
      const std::uint16_t bc = random();
      const std::uint16_t de = random();
      const std::uint16_t hl = random();
      const std::uint16_t sp = random();
      reference.B = static_cast<std::uint8_t>(bc >> 8);
      reference.C = static_cast<std::uint8_t>(bc);
      reference.D = static_cast<std::uint8_t>(de >> 8);
      reference.E = static_cast<std::uint8_t>(de);
      reference.H = static_cast<std::uint8_t>(hl >> 8);
      reference.L = static_cast<std::uint8_t>(hl);
      reference.SP = sp;
      // PUSH PSW and an interrupt's BRKEM leave MD clear; start_at() keeps the mode.
      cpu.regs[cpu.kAx] = reference.A;
      cpu.regs[cpu.kCx] = bc;
      cpu.regs[cpu.kDx] = de;
      cpu.regs[cpu.kBx] = hl;
      cpu.regs[cpu.kBp] = sp;
      cpu.set_flags_8080(static_cast<std::uint8_t>(psw));
      cpu.start_at(0x1000, pc);
      cpu.step();
      reference.step();

      INFO(std::format("opcode {:02X} at {:04X}, PSW {:04X}", opcode, pc, psw));
      REQUIRE_FALSE(cpu.native_mode());
      const bool subtracts = (opcode & 0xF0) == 0x90 || (opcode & 0xF8) == 0xB8 || opcode == 0xD6 || opcode == 0xDE ||
                             opcode == 0xFE || (opcode < 0x40 && (opcode & 7) == 5);
      const bool ands = (opcode & 0xF8) == 0xA0 || opcode == 0xE6;
      const int flags = (reference.SF ? 0x80 : 0) | (reference.ZF ? 0x40 : 0) | (reference.HF ? 0x10 : 0) |
                        (reference.PF ? 4 : 0) | (reference.CF ? 1 : 0);
      const int mask = subtracts || ands || opcode == 0x27 ? 0xC5 : 0xD5;
      REQUIRE((cpu.flags() & mask) == (flags & mask));
      if (subtracts) {
        REQUIRE(((cpu.flags() & 0x10) == 0) == reference.HF);
      }
      REQUIRE((cpu.regs[cpu.kAx] & 0xFF) == reference.A);
      REQUIRE(cpu.regs[cpu.kCx] == ((reference.B << 8) | reference.C));
      REQUIRE(cpu.regs[cpu.kDx] == ((reference.D << 8) | reference.E));
      REQUIRE(cpu.regs[cpu.kBx] == ((reference.H << 8) | reference.L));
      REQUIRE(cpu.regs[cpu.kBp] == reference.SP);
      REQUIRE(cpu.ip() == reference.PC);
      for (const int address : {sp - 2, sp - 1, sp + 0, sp + 1, hl + 0, bc + 0, de + 0}) {
        const auto at = static_cast<std::uint16_t>(address);
        if ((opcode == 0xF5 || opcode == 0xC5) && at == static_cast<std::uint16_t>(sp - 2)) {
          store(at, 0); // the fixed bits of F differ
        }
        REQUIRE(board.memory[0x10000U + at] == bus.memory[at]);
      }
    }
  }
}

TEMPLATE_TEST_CASE("V30: a state saved between any two steps carries on the same", "[devices][x86][v30]", Bus8, Bus16) {
  using TestBoard = typename TestType::Board;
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
  if (GENERATE(false, true)) { // in 8080 mode
    enter_8080_mode(first);
  }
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
