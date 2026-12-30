// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/f8/f8.h"
#include "devices/cpu/f8/f8_disassembler.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

namespace {

struct Bus {
  std::array<std::uint8_t, 0x10000> memory{};
  std::array<std::uint8_t, 256> ports{};
  std::uint16_t vector = 0x0300;
  int acknowledged = 0;
  bool interrupt_seen = false;

  std::uint8_t read(std::uint16_t address) { return memory[address]; }
  void write(std::uint16_t address, std::uint8_t value) { memory[address] = value; }
  std::uint8_t input(std::uint8_t port) { return ports[port]; }
  void output(std::uint8_t port, std::uint8_t value) { ports[port] = value; }
  std::uint16_t interrupt_vector() {
    ++acknowledged;
    return vector;
  }
  void instruction_start(std::uint16_t /*pc*/, bool interrupt) { interrupt_seen = interrupt_seen || interrupt; }
};
using Cpu = vitrine::devices::F8<Bus>;

struct Machine {
  Bus bus;
  Cpu cpu{bus};

  explicit Machine(std::initializer_list<std::uint8_t> program) {
    std::copy(program.begin(), program.end(), bus.memory.begin());
    cpu.reset();
    cpu.step(); // the first instruction is a NOP in every program here, and takes the reset's clocks
  }
  int run(int instructions) {
    int clocks = 0;
    for (int count = 0; count < instructions; ++count) {
      clocks += cpu.step();
    }
    return clocks;
  }
};

constexpr std::uint8_t kNop = 0x2B;

} // namespace

TEST_CASE("F8 arithmetic and flags", "[f8]") {
  Machine machine{kNop, 0x20, 0x7F, 0x24, 0x01, 0x25, 0x80, 0x18, 0x1F, 0x13};
  auto& cpu = machine.cpu;
  machine.run(2); // LI 7F, AI 1
  CHECK(cpu.A == 0x80);
  CHECK(cpu.W == Cpu::kOverflow);
  machine.run(1); // CI 80
  CHECK(cpu.A == 0x80);
  CHECK(cpu.W == (Cpu::kZero | Cpu::kPositive | Cpu::kCarry));
  machine.run(1); // COM
  CHECK(cpu.A == 0x7F);
  CHECK(cpu.W == Cpu::kPositive);
  machine.run(1); // INC
  CHECK(cpu.A == 0x80);
  machine.run(1); // SL 1
  CHECK(cpu.A == 0);
  CHECK(cpu.W == (Cpu::kZero | Cpu::kPositive));
}

TEST_CASE("F8 decimal addition", "[f8]") {
  // 38 + 47: LI 38+66, LR 0,A, LI 47, ASD 0
  Machine machine{kNop, 0x20, 0x9E, 0x50, 0x20, 0x47, 0xD0};
  machine.run(4);
  CHECK(machine.cpu.A == 0x85);
  // 65 + 72 carries
  Machine other{kNop, 0x20, 0xCB, 0x50, 0x20, 0x72, 0xD0};
  other.run(4);
  CHECK(other.cpu.A == 0x37);
  CHECK((other.cpu.W & Cpu::kCarry) != 0);
}

TEST_CASE("F8 scratchpad and its pointer", "[f8]") {
  // LISU 2, LISL 7, LIS 5, LR I,A, LR A,IS, DS D
  Machine machine{kNop, 0x62, 0x6F, 0x75, 0x5D, 0x0A, 0x3E};
  auto& cpu = machine.cpu;
  machine.run(5);
  CHECK(cpu.scratchpad[027] == 5);
  CHECK(cpu.A == 020); // the pointer went round within its eight
  cpu.scratchpad[020] = 1;
  machine.run(1);
  CHECK(cpu.scratchpad[020] == 0);
  CHECK((cpu.W & Cpu::kZero) != 0);
  CHECK(cpu.ISAR == 027);
}

TEST_CASE("F8 calls, branches and data counters", "[f8]") {
  Machine machine{kNop, 0x28, 0x01, 0x00, 0x90, 0xFE};
  auto& bus = machine.bus;
  auto& cpu = machine.cpu;
  // at 0100: DCI 0234, LM, XDC, LR K,P, PK
  const std::array<std::uint8_t, 7> routine = {0x2A, 0x02, 0x34, 0x16, 0x2C, 0x08, 0x0C};
  std::copy(routine.begin(), routine.end(), bus.memory.begin() + 0x100);
  bus.memory[0x234] = 0x99;
  CHECK(machine.run(1) == 26);
  CHECK(cpu.pc() == 0x100);
  CHECK(cpu.PC1 == 4);
  CHECK(machine.run(1) == 24);
  CHECK(machine.run(1) == 10);
  CHECK(cpu.A == 0x99);
  CHECK(cpu.DC0 == 0x235);
  machine.run(1);
  CHECK(cpu.DC1 == 0x235);
  machine.run(2);
  CHECK(cpu.pc() == 4);
  CHECK(machine.run(1) == 14); // BR to itself less one: 5 - 2 = 3
  CHECK(cpu.pc() == 3);
}

TEST_CASE("F8 clocks", "[f8]") {
  Machine machine{kNop, kNop, 0x30, 0x70, 0xA0, 0xA4, 0xB4, 0x94, 0x05, 0x84, 0x01};
  CHECK(machine.run(1) == 4);  // NOP
  CHECK(machine.run(1) == 6);  // DS
  CHECK(machine.run(1) == 4);  // CLR
  CHECK(machine.run(1) == 8);  // INS 0
  CHECK(machine.run(1) == 16); // INS 4
  CHECK(machine.run(1) == 16); // OUTS 4
  CHECK(machine.run(1) == 12); // BNZ, not taken: the port read 0
  CHECK(machine.run(1) == 14); // BZ, taken
}

TEST_CASE("F8 interrupts", "[f8]") {
  Machine machine{kNop, 0x1B, kNop, kNop};
  auto& cpu = machine.cpu;
  machine.bus.memory[0x300] = 0x1C; // POP
  cpu.set_interrupt(true);
  machine.run(1); // EI: not yet
  CHECK(machine.bus.acknowledged == 0);
  CHECK(machine.run(1) == 28);
  CHECK(machine.bus.acknowledged == 1);
  CHECK(cpu.pc() == 0x300);
  CHECK((cpu.W & Cpu::kInterrupts) == 0);
  machine.run(1);
  CHECK(machine.bus.interrupt_seen);
  CHECK(cpu.pc() == 3);
}

TEST_CASE("F8 disassembler", "[f8]") {
  const std::array<std::uint8_t, 24> code = {0x20, 0x12, 0x28, 0x12, 0x34, 0x4D, 0x5A, 0x94, 0xFE, 0x70,
                                             0x2D, 0xA4, 0x62, 0x3E, 0x8E, 0x8F, 0x02, 0,    0,    0};
  const auto text = [&](std::uint16_t at) {
    return vitrine::devices::disassemble_f8(
               at, [&](std::uint16_t address) { return address < code.size() ? code[address] : std::uint8_t{0}; })
        .text;
  };
  CHECK(text(0) == "LI   H'12'");
  CHECK(text(2) == "PI   H'1234'");
  CHECK(text(5) == "LR   A,I");
  CHECK(text(6) == "LR   HU,A");
  CHECK(text(7) == "BNZ  H'0006'");
  CHECK(text(9) == "CLR");
  CHECK(text(10) == "ILLEGAL");
  CHECK(text(11) == "INS  H'04'");
  CHECK(text(12) == "LISU 2");
  CHECK(text(13) == "DS   D");
  CHECK(text(14) == "ADC");
  CHECK(text(15) == "BR7  H'0012'");
}

TEST_CASE("F8 reset clears enabled interrupts and keeps scratchpad RAM", "[f8]") {
  Bus bus;
  Cpu cpu{bus};
  bus.memory[0] = kNop;
  cpu.PC0 = 0x1234;
  cpu.PC1 = 0x5678;
  cpu.A = 0x7E;
  cpu.W = (Cpu::kInterrupts | Cpu::kCarry);
  cpu.scratchpad[0] = 0x55;

  cpu.reset();

  // Reset copies the old PC0 to PC1, clears interrupt enable, and fetches address 0.
  CHECK(cpu.PC0 == 1);
  CHECK(cpu.PC1 == 0x1234);
  CHECK(cpu.pc() == 0);
  CHECK((cpu.W & Cpu::kInterrupts) == 0);
  CHECK(cpu.A == 0x7E);
  CHECK(cpu.scratchpad[0] == 0x55);
  CHECK(cpu.elapsed() == 10); // reset's six-clock fetch plus the NOP fetch's four clocks
}

TEST_CASE("F8 decrementing scratchpad zero wraps to FF", "[f8]") {
  Machine machine{kNop, 0x30};
  machine.cpu.scratchpad[0] = 0;

  machine.run(1);

  // DS subtracts 1: 00h minus 01h is FFh.
  CHECK(machine.cpu.scratchpad[0] == 0xFF);
  CHECK(machine.cpu.W == 0);
}

TEST_CASE("F8 a DCI data counter at FFFF loads and wraps to zero", "[f8]") {
  Machine machine{kNop, 0x2A, 0xFF, 0xFF, 0x16};
  machine.bus.memory[0xFFFF] = 0x55;

  machine.run(1); // DCI FFFF
  CHECK(machine.cpu.DC0 == 0xFFFF);

  machine.run(1); // LM
  // LM reads FFFF, then increments DC0, which is an unsigned 16-bit counter.
  CHECK(machine.cpu.A == 0x55);
  CHECK(machine.cpu.DC0 == 0);
}

TEST_CASE("F8 input and output use port four", "[f8]") {
  Machine machine{kNop, 0x26, 0x04, 0x27, 0x04};
  machine.bus.ports[4] = 0xA5;

  machine.run(1); // INS 04
  CHECK(machine.cpu.A == 0xA5);
  CHECK(machine.cpu.W == 0);

  machine.cpu.A = 0x3C;
  machine.run(1); // OUT 04
  CHECK(machine.bus.ports[4] == 0x3C);
}

TEST_CASE("F8 savestate in a load and add sequence", "[f8]") {
  Machine first{kNop, 0x20, 0x12, 0x24, 0x01};
  first.run(1); // LI 12
  CHECK(first.cpu.A == 0x12);

  std::vector<std::byte> saved;
  {
    auto writer = vitrine::emu::StateArchive::writer(saved);
    first.cpu.sync_state(writer);
  }

  Machine second{kNop, 0x20, 0x12, 0x24, 0x01};
  second.run(1); // LI 12
  {
    auto reader = vitrine::emu::StateArchive::reader(saved);
    second.cpu.sync_state(reader);
    reader.finish();
  }

  first.run(1); // AI 01
  second.run(1);

  // A load before an add leaves 12h, and adding 01h leaves 13h in both machines.
  CHECK(first.cpu.A == 0x13);
  CHECK(second.cpu.A == 0x13);
  CHECK(first.cpu.W == second.cpu.W);
  CHECK(first.cpu.pc() == second.cpu.pc());
}
