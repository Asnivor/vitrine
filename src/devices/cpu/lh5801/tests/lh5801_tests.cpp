// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The LH5801 on a bus of plain memory: arithmetic and its flags, the stack, the table calls, the second space, the
// timer's sequence and its interrupt.

#include "devices/cpu/lh5801/lh5801.h"
#include "devices/cpu/lh5801/lh5801_disassembler.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <vector>

namespace {

using namespace vitrine;

struct Bus {
  std::array<std::uint8_t, 0x10000> memory{};
  std::array<std::uint8_t, 0x10000> second{};
  std::uint8_t pins = 0xFF;

  std::uint8_t read(std::uint16_t address, bool me1) { return me1 ? second[address] : memory[address]; }
  void write(std::uint16_t address, std::uint8_t value, bool me1) { (me1 ? second : memory)[address] = value; }
  std::uint8_t input() { return pins; }
  void instruction_start(std::uint16_t /*pc*/) {}

  void program(std::initializer_list<std::uint8_t> bytes, std::uint16_t at = 0x1000) {
    for (const std::uint8_t byte : bytes) {
      memory[at++] = byte;
    }
    memory[0xFFFE] = 0x10; // the vectors are high byte first
    memory[0xFFFF] = 0x00;
  }
};

using Cpu = devices::Lh5801<Bus>;

void run(Cpu& cpu, int instructions) {
  for (int count = 0; count < instructions; ++count) {
    cpu.step();
  }
}

} // namespace

TEST_CASE("LH5801: a listing of both pages", "[lh5801][disassembler]") {
  struct Case {
    std::vector<std::uint8_t> bytes;
    const char* text;
  };
  const Case cases[] = {
      {{0x38}, "NOP"},
      {{0x18}, "STA YH"},
      {{0x2C}, "DCS (U)"},
      {{0x48, 0x12}, "LDI XH,$12"},
      {{0x6F, 0x80}, "ADI (U),$80"},
      {{0x83, 0x10}, "BCS $1012"},
      {{0x99, 0x02}, "BZR $1000"},
      {{0x88, 0x05}, "LOP UL,$0FFD"},
      {{0xA5, 0x78, 0x9A}, "LDA ($789A)"},
      {{0xAA, 0x78, 0x4F}, "LDI S,$784F"},
      {{0xBE, 0xE2, 0x43}, "SJP $E243"},
      {{0xC2}, "VEJ ($C2)"},
      {{0xCD, 0x14}, "VMJ ($14)"},
      {{0xE9, 0x76, 0x4E, 0xFE}, "ANI ($764E),$FE"},
      {{0x39}, "DB $39"},
      {{0xFD, 0x5A}, "STX Y"},
      {{0xFD, 0x0A}, "POP X"},
      {{0xFD, 0xBA}, "ITA"},
      {{0xFD, 0xAE, 0xF0, 0x0E}, "STA #($F00E)"},
      {{0xFD, 0xE9, 0xF0, 0x0E, 0x01}, "ANI #($F00E),$01"},
      {{0xFD, 0x00}, "DB $FD,$00"},
  };
  for (const Case& c : cases) {
    const auto peek = [&](std::uint16_t address) { return c.bytes.at(address - 0x1000u); };
    const auto line = devices::disassemble_lh5801(0x1000, peek);
    CHECK(line.text == c.text);
    CHECK(line.length == static_cast<int>(c.bytes.size()));
  }
}

TEST_CASE("LH5801: additions, subtractions and decimal", "[lh5801]") {
  Bus bus;
  Cpu cpu(bus);
  // LDI A,7F; REC; ADI A,01 (overflow); SEC; SBI A,80 (back to 0, carry kept); REC; LDI A,19; LDI X,2000; DCA (X)
  bus.program({0xB5, 0x7F, 0xF9, 0xB3, 0x01, 0xFB, 0xB1, 0x80, 0xF9, 0xB5, 0x19, 0x48, 0x20, 0x4A, 0x00, 0x8C});
  bus.memory[0x2000] = 0x28;
  cpu.power_on();
  CHECK(cpu.pc() == 0x1000);
  run(cpu, 3);
  CHECK(cpu.a() == 0x80);
  CHECK((cpu.t() & Cpu::kOverflow) != 0);
  CHECK((cpu.t() & Cpu::kHalfCarry) != 0);
  CHECK((cpu.t() & Cpu::kCarry) == 0);
  run(cpu, 2);
  CHECK(cpu.a() == 0x00);
  CHECK((cpu.t() & Cpu::kZero) != 0);
  CHECK((cpu.t() & Cpu::kCarry) != 0); // no borrow
  run(cpu, 5);
  CHECK(cpu.a() == 0x47); // 19 + 28 in decimal
}

TEST_CASE("LH5801: the stack, a table call, a loop and the second space", "[lh5801]") {
  Bus bus;
  Cpu cpu(bus);
  // LDI S,3000; SJP 1100; VEJ (C2); LDI UL,3; (loop) INC A; LOP loop; LDA #(4000); STA #(4001); ITA
  bus.program({0xAA, 0x30, 0x00, 0xBE, 0x11, 0x00, 0xC2, 0x6A, 0x03, 0xDD, 0x88,
               0x03, 0xFD, 0xA5, 0x40, 0x00, 0xFD, 0xAE, 0x40, 0x01, 0xFD, 0xBA});
  bus.program({0xB5, 0x11, 0x9A}, 0x1100); // LDI A,11; RTN
  bus.program({0xB5, 0x20, 0x9A}, 0x1200); // LDI A,20; RTN
  bus.memory[0xFFC2] = 0x12;               // the table's word for C2
  bus.memory[0xFFC3] = 0x00;
  bus.second[0x4000] = 0x5A;
  bus.pins = 0xF7;
  cpu.power_on();
  run(cpu, 2);
  CHECK(cpu.pc() == 0x1100);
  CHECK(cpu.sp() == 0x2FFE);
  CHECK(bus.memory[0x2FFF] == 0x10); // the return address, high byte first as it reads
  CHECK(bus.memory[0x3000] == 0x06);
  run(cpu, 2);
  CHECK(cpu.pc() == 0x1006);
  CHECK(cpu.a() == 0x11);
  run(cpu, 3); // the call through the table and back
  CHECK(cpu.pc() == 0x1007);
  CHECK(cpu.a() == 0x20);
  run(cpu, 1 + 2 * 4); // UL of 3 goes round four times
  CHECK(cpu.a() == 0x24);
  CHECK(cpu.u() == 0x00FF);
  run(cpu, 2);
  CHECK(bus.second[0x4001] == 0x5A);
  CHECK(bus.memory[0x4001] == 0x00);
  run(cpu, 1);
  CHECK(cpu.a() == 0xF7);
}

TEST_CASE("LH5801: the timer counts by its polynomial and interrupts at 1FF", "[lh5801]") {
  Bus bus;
  Cpu cpu(bus);
  // LDI S,3000; LDI A,0F; AM0; SIE; NOP for ever
  bus.program({0xAA, 0x30, 0x00, 0xB5, 0x0F, 0xFD, 0xCE, 0xFD, 0x81});
  for (std::uint16_t at = 0x1009; at < 0x1100; ++at) {
    bus.memory[at] = 0x38;
  }
  bus.program({0xFD, 0xAA, 0x8A}, 0x1800); // LDA T; RTI
  bus.memory[0xFFFA] = 0x18;
  bus.memory[0xFFFB] = 0x00;
  cpu.power_on();
  run(cpu, 3);
  CHECK(cpu.timer() == 0x00F);
  // The manual's table: 00F, 01F, 03F, 07F, 0FF, 1FF are counts 506 to 511.
  int cycles = 0;
  int steps = 0;
  while (cpu.pc() != 0x1800 && steps < 200) {
    cycles += cpu.step();
    ++steps;
  }
  CHECK(cpu.pc() == 0x1800);
  CHECK(cpu.timer() == 0x1FF);
  CHECK(cycles > 4 * Cpu::kTimerCycles);
  CHECK(cycles <= 5 * Cpu::kTimerCycles + 40);
  CHECK((cpu.t() & Cpu::kInterruptEnable) == 0);
  run(cpu, 2);
  CHECK((cpu.t() & Cpu::kInterruptEnable) != 0); // RTI brings the flags back
}

TEST_CASE("LH5801: HLT waits for an interrupt, and OFF clears the power flip-flop", "[lh5801]") {
  Bus bus;
  Cpu cpu(bus);
  bus.program({0xAA, 0x30, 0x00, 0xFD, 0x81, 0xFD, 0xB1, 0xFD, 0x4C}); // LDI S; SIE; HLT; OFF
  bus.program({0x8A}, 0x1800);
  bus.memory[0xFFF8] = 0x18;
  bus.memory[0xFFF9] = 0x00;
  cpu.power_on();
  run(cpu, 10);
  CHECK(cpu.halted());
  CHECK(cpu.pc() == 0x1007);
  cpu.set_mi(true);
  cpu.step();
  CHECK(cpu.pc() == 0x1800);
  CHECK_FALSE(cpu.halted());
  run(cpu, 2);
  CHECK_FALSE(cpu.bf());
}

TEST_CASE("LH5801: ADR adds A to a pair and leaves the pair's carry", "[lh5801]") {
  Bus bus;
  Cpu cpu(bus);
  // LDI YH,12; LDI YL,F0; LDI A,20; ADR Y; LDI YH,FF; LDI YL,F0; ADR Y
  bus.program({0x58, 0x12, 0x5A, 0xF0, 0xB5, 0x20, 0xFD, 0xDA, 0x58, 0xFF, 0x5A, 0xF0, 0xFD, 0xDA});
  cpu.power_on();
  run(cpu, 4);
  CHECK(cpu.y() == 0x1310);
  CHECK((cpu.t() & Cpu::kCarry) == 0); // the low half's carry went into the high half
  run(cpu, 3);
  CHECK(cpu.y() == 0x0010);
  CHECK((cpu.t() & Cpu::kCarry) != 0);
}

TEST_CASE("LH5801: power-on starts at the reset vector with cleared registers", "[lh5801]") {
  Bus bus;
  Cpu cpu(bus);
  bus.program({0x38});
  bus.memory[0xFFFE] = 0x20;
  bus.memory[0xFFFF] = 0x00;
  cpu.set_x(0x1234);
  cpu.set_y(0x5678);
  cpu.set_u(0x9ABC);
  cpu.set_a(0xDE);
  cpu.set_t(Cpu::kCarry);
  cpu.power_on();

  CHECK(cpu.a() == 0);
  CHECK(cpu.t() == 0);
  CHECK(cpu.x() == 0);
  CHECK(cpu.y() == 0);
  CHECK(cpu.u() == 0);
  CHECK(cpu.sp() == 0);
  CHECK(cpu.timer() == 0);
  CHECK(cpu.bf());
  CHECK(cpu.pc() == 0x2000);
}

TEST_CASE("LH5801: signed overflow and half carry follow 7F plus 01", "[lh5801]") {
  Bus bus;
  Cpu cpu(bus);
  bus.program({0xB5, 0x7F, 0xB3, 0x01});
  cpu.power_on();
  run(cpu, 2);

  CHECK(cpu.a() == 0x80);
  CHECK((cpu.t() & Cpu::kZero) == 0);
  CHECK((cpu.t() & Cpu::kCarry) == 0);
  CHECK((cpu.t() & Cpu::kHalfCarry) != 0);
  CHECK((cpu.t() & Cpu::kOverflow) != 0);
}

TEST_CASE("LH5801: AM0 AM1 and CDV control the timer loading and divider", "[lh5801]") {
  Bus bus;
  Cpu cpu(bus);
  bus.program({0xB5, 0xA5, 0xFD, 0xCE, 0xB5, 0x35, 0xFD, 0xDE, 0xFD, 0x8E});
  cpu.power_on();
  run(cpu, 3);
  CHECK(cpu.timer() == 0x0A5);
  run(cpu, 2);
  CHECK(cpu.timer() == 0x135);
}

TEST_CASE("LH5801: NMI takes priority and resumes RTI flags", "[lh5801]") {
  Bus bus;
  Cpu cpu(bus);
  bus.program({0xFD, 0x81, 0x38});
  bus.program({0xFD, 0xAA, 0x8A}, 0x1800);
  bus.memory[0xFFFC] = 0x18;
  bus.memory[0xFFFD] = 0x00;
  cpu.power_on();
  cpu.set_t(Cpu::kCarry | Cpu::kInterruptEnable);
  cpu.set_nmi(true);
  cpu.step();

  CHECK(cpu.pc() == 0x1800);
  CHECK((cpu.t() & Cpu::kInterruptEnable) == 0);
  run(cpu, 2);
  CHECK((cpu.t() & Cpu::kInterruptEnable) != 0); // RTI restores the pushed flags
}

TEST_CASE("LH5801: restoring HLT state wakes both CPUs on the same interrupt", "[lh5801]") {
  Bus first_bus;
  Cpu first(first_bus);
  first_bus.program({0xFD, 0x81, 0xFD, 0xB1});
  first_bus.program({0x8A}, 0x1800);
  first_bus.memory[0xFFF8] = 0x18;
  first_bus.memory[0xFFF9] = 0x00;
  first.power_on();
  run(first, 2);
  CHECK(first.halted());

  std::vector<std::byte> saved;
  auto writer = emu::StateArchive::writer(saved);
  first.sync_state(writer);

  Bus second_bus;
  Cpu second(second_bus);
  second_bus.program({0xFD, 0x81, 0xFD, 0xB1});
  second_bus.program({0x8A}, 0x1800);
  second_bus.memory[0xFFF8] = 0x18;
  second_bus.memory[0xFFF9] = 0x00;
  second.power_on();
  run(second, 2);
  auto reader = emu::StateArchive::reader(saved);
  second.sync_state(reader);
  reader.finish();

  first.set_mi(true);
  second.set_mi(true);
  first.step();
  second.step();
  CHECK(first.pc() == second.pc());
  CHECK(first.halted() == second.halted());
  CHECK(first.pc() == 0x1800);
  CHECK_FALSE(first.halted());
}
