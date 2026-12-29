// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/mb88xx/mb88xx.h"
#include "devices/cpu/mb88xx/mb88xx_disassembler.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>

namespace {

using vitrine::devices::disassemble_mb88xx;
using vitrine::devices::Mb8841;

struct Board {
  std::uint8_t k = 0;
  std::array<std::uint8_t, 4> r_in{};
  std::array<std::uint8_t, 4> r{};
  std::uint8_t p = 0;
  std::uint8_t o = 0;
  bool serial = true;
};
struct Link {
  Board* board;
  std::uint8_t k_in() { return board->k; }
  std::uint8_t r_in(unsigned port) { return board->r_in[port]; }
  void r_out(unsigned port, std::uint8_t value) { board->r[port] = value; }
  void p_out(std::uint8_t value) { board->p = value; }
  void o_out(std::uint8_t index) { board->o = index; }
  bool serial_in() { return board->serial; }
  void instruction(std::uint16_t /*pc*/) {}
};
using Cpu = Mb8841<Link>;

struct Machine {
  std::array<std::uint8_t, Cpu::kRomBytes> rom{};
  Board board;
  Cpu cpu{Link{&board}};

  explicit Machine(std::initializer_list<int> program) {
    put(0, program);
    cpu.set_rom(rom);
    cpu.reset();
  }
  void put(std::size_t at, std::initializer_list<int> bytes) {
    for (const int byte : bytes) {
      rom[at++] = static_cast<std::uint8_t>(byte);
    }
  }
  int run(int instructions) {
    int cycles = 0;
    for (int count = 0; count < instructions; ++count) {
      cycles += cpu.step();
    }
    return cycles;
  }
};

constexpr int kStatus = 1;
constexpr int kZero = 2;
constexpr int kCarry = 4;

} // namespace

TEST_CASE("MB8841: sums and comparisons", "[mb88xx]") {
  // LI 9; AI 7; DAA; CI 6; CI 5; LI 3; NEG
  Machine machine({0x99, 0x77, 0x10, 0xB6, 0xB5, 0x93, 0x2D});
  machine.run(2);
  CHECK(machine.cpu.a() == 0);
  CHECK(machine.cpu.flags() == (kZero | kCarry));
  machine.run(1); // the carry of before asks for the correction, and there is none after it
  CHECK(machine.cpu.a() == 6);
  CHECK(machine.cpu.flags() == (kStatus | kZero));
  machine.run(1);
  CHECK(machine.cpu.flags() == kZero);
  machine.run(1);
  CHECK(machine.cpu.flags() == (kStatus | kCarry));
  machine.run(2);
  CHECK(machine.cpu.a() == 13);
}

TEST_CASE("MB8841: the memory", "[mb88xx]") {
  // LXI 5; LYI 15; LI 7; STIC; LYI 15; ICM; SBIT 1; TBIT 1; L; XD 2; LI 1; ROR
  Machine machine({0x5D, 0x8F, 0x97, 0x0A, 0x8F, 0x09, 0x31, 0x39, 0x0D, 0x52, 0x91, 0x1C});
  machine.run(4);
  CHECK(machine.cpu.ram()[0x5F] == 7);
  CHECK(machine.cpu.y() == 0);
  CHECK(machine.cpu.flags() == kZero); // the end of the file
  machine.run(4);
  CHECK(machine.cpu.ram()[0x5F] == 10);
  CHECK((machine.cpu.flags() & kStatus) == 0);
  machine.run(2);
  CHECK(machine.cpu.ram()[2] == 10);
  CHECK(machine.cpu.a() == 0);
  machine.run(2);
  CHECK(machine.cpu.a() == 0);
  CHECK(machine.cpu.flags() == (kZero | kCarry));
}

TEST_CASE("MB8841: jumps and calls", "[mb88xx]") {
  // CALL 345; TSTZ; JMP 10; JMP 20
  Machine machine({0x63, 0x45, 0x29, 0xCA, 0xD4});
  machine.put(0x345, {0x90, 0x2C});       // LI 0; RTS
  machine.put(0x014, {0x92, 0x3D, 0x03}); // LI 2; JPA 0C0
  CHECK(machine.run(1) == 2);
  CHECK(machine.cpu.pc() == 0x345);
  machine.run(2);
  CHECK(machine.cpu.pc() == 2);
  machine.run(2); // the test turned the status off, so this isn't taken
  CHECK(machine.cpu.pc() == 4);
  machine.run(1);
  CHECK(machine.cpu.pc() == 0x14);
  machine.run(2);
  CHECK(machine.cpu.pc() == 0xC8);
}

TEST_CASE("MB8841: the ports", "[mb88xx]") {
  // LI 5; OUTP; SETC; OUTO; LYI 2; OUTR; INR; LYI 13; SETR; INK
  Machine machine({0x95, 0x02, 0x21, 0x01, 0x82, 0x03, 0x13, 0x8D, 0x20, 0x12});
  machine.board.r_in = {0, 0, 9, 4};
  machine.board.k = 3;
  machine.run(6);
  CHECK(machine.board.p == 5);
  CHECK(machine.board.o == 0x15);
  CHECK(machine.board.r[2] == 5);
  machine.run(1);
  CHECK(machine.cpu.a() == 9);
  machine.run(2);
  CHECK(machine.board.r[3] == 6);
  machine.run(1);
  CHECK(machine.cpu.a() == 3);
}

TEST_CASE("MB8841: the timer interrupts", "[mb88xx]") {
  // LI 15; TATH; TATL; EN 82; SETC; JMP 6
  Machine machine({0x9F, 0x05, 0x06, 0x3E, 0x82, 0x21, 0xC6});
  machine.run(4);
  CHECK(machine.cpu.timer() == 0xFF);
  int cycles = 2; // of EN, which the timer counts already
  int last = 0;
  while (machine.cpu.pc() == 5 || machine.cpu.pc() == 6) {
    last = machine.run(1);
    cycles += last;
  }
  CHECK(last == 4);
  CHECK(cycles == 32 + 3);
  CHECK(machine.cpu.pc() == 4);
}

TEST_CASE("MB8841: the interrupt from outside, and back", "[mb88xx]") {
  Machine machine({0xC8, 0, 0x90, 0x3C, 0, 0, 0, 0, 0x3E, 0x04, 0x21, 0x9F, 0xCC}); // RTI is at 3
  machine.run(4);
  CHECK(machine.cpu.pc() == 12);
  machine.cpu.set_irq(true);
  machine.run(1);
  CHECK(machine.cpu.pc() == 2);
  machine.run(2);
  CHECK(machine.cpu.pc() == 12);
  CHECK((machine.cpu.flags() & kCarry) != 0);
  CHECK((machine.cpu.flags() & kZero) == 0);
}

TEST_CASE("MB8841: the serial port", "[mb88xx]") {
  Machine machine({0x3E, 0x20, 0, 0, 0x27, 0x17}); // EN 20; NOP; NOP; TSTS; TSA
  machine.run(3);
  machine.run(1);
  CHECK((machine.cpu.flags() & kStatus) == 0);
  machine.board.serial = false;
  machine.run(1);
  CHECK(machine.cpu.a() == 15);
}

TEST_CASE("MB8840 family is listed", "[mb88xx]") {
  CHECK(disassemble_mb88xx(0, 0x2F, 0).text == "EOR");
  CHECK(disassemble_mb88xx(0, 0x3A, 0).text == "TBIT 2");
  CHECK(disassemble_mb88xx(0, 0x3E, 0x82).text == "EN 82");
  CHECK(disassemble_mb88xx(0, 0x5D, 0).text == "LXI 5");
  CHECK(disassemble_mb88xx(0, 0x63, 0x45).text == "CALL 345");
  CHECK(disassemble_mb88xx(0, 0x63, 0x45).length == 2);
  CHECK(disassemble_mb88xx(0, 0xB6, 0).text == "CI 6");
  CHECK(disassemble_mb88xx(0x7C1, 0xC5, 0).text == "JMP 7C5");
}
