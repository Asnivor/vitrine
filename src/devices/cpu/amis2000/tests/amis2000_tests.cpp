// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/amis2000/amis2000.h"
#include "devices/cpu/amis2000/amis2000_disassembler.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>

namespace {

using vitrine::devices::AmiS2152;
using vitrine::devices::disassemble_amis2000;

struct Board {
  std::uint8_t i = 0x0F;
  std::uint8_t d_in = 0;
  std::uint8_t d = 0;
  std::uint16_t a = 0;
  bool f = false;
};
struct Link {
  Board* board;
  std::uint8_t i_in() { return board->i; }
  std::uint8_t d_in() { return board->d_in; }
  void d_out(std::uint8_t value) { board->d = value; }
  void a_out(std::uint16_t value) { board->a = value; }
  void f_out(bool level) { board->f = level; }
  void instruction(std::uint16_t /*pc*/) {}
};
using Cpu = AmiS2152<Link>;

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

} // namespace

TEST_CASE("S2000: sums skip without a carry", "[amis2000]") {
  Machine machine({0x79, 0x71, 0x57, 0x7C, 0x52, 0x73, 0x10}); // LAI 9; LAI 1; ADIS 7; LAI 12; ADIS 2; LAI 3; CMA
  machine.run(3);
  CHECK(machine.cpu.acc() == 0);
  machine.run(4); // 14 has no carry, so LAI 3 is skipped
  CHECK(machine.cpu.acc() == 1);
}

TEST_CASE("S2000: the memory's pointer", "[amis2000]") {
  // LBF 2; LBZ 1; LAI 6; XCI 1; LAI 3; LAM 0; STM 2; LAI 7; XAE; LBEP 1
  Machine machine({0x46, 0x41, 0x76, 0x32, 0x73, 0x3F, 0x22, 0x77, 0x0D, 0x4D});
  machine.run(1);
  CHECK(machine.cpu.b() == 0x2F);
  machine.run(3); // the second pointer doesn't count
  CHECK(machine.cpu.ram()[0x2F] == 6);
  CHECK(machine.cpu.b() == 0x30);
  machine.run(1); // and the end of the file skips this
  CHECK(machine.cpu.acc() == 0);
  machine.run(2);
  CHECK(machine.cpu.ram()[0x30] == 4);
  machine.run(3);
  CHECK(machine.cpu.b() == 0x18);
}

TEST_CASE("S2000: pages and calls", "[amis2000]") {
  Machine machine({0x85, 0x6D, 0x6E, 0xC1}); // JMS 5 of the page 15; PP 2; PP 1; JMP 1, which is at $481
  machine.put(0x3C5, {0x02});
  CHECK(machine.run(1) == 2);
  CHECK(machine.cpu.pc() == 0x3C5);
  machine.run(1);
  CHECK(machine.cpu.pc() == 1);
  machine.run(3);
  CHECK(machine.cpu.pc() == 0x481);
  machine.run(1);
  CHECK(machine.cpu.pc() == 0x482); // nothing is there
}

TEST_CASE("S2000: the outputs", "[amis2000]") {
  // LAI 1; EUR; DISN; LBZ 0; LAI 3; XAB; PSL; MVS; LAI 8; XC 0; LAI 5; DISB
  Machine machine({0x71, 0x0F, 0x1B, 0x40, 0x73, 0x13, 0x05, 0x19, 0x78, 0x3B, 0x75, 0x18});
  CHECK(machine.board.a == 0x1FFF);
  machine.run(3);
  CHECK(machine.board.d == 0x30); // b and c, turned round
  machine.run(4);
  CHECK(machine.board.a == 0x1FFF);
  machine.run(1);
  CHECK(machine.board.a == 0x1FF7);
  CHECK(machine.board.d == 0);
  machine.run(4);
  CHECK(machine.board.d == 0x85);
}

TEST_CASE("S2000: the inputs", "[amis2000]") {
  Machine machine({0x72, 0x29, 0x0A, 0x29, 0x0B}); // LAI 2; SZI; STC; SZI; RSC
  machine.run(3);
  CHECK(machine.cpu.carry());
  machine.board.i = 0x0D;
  machine.run(2);
  CHECK(machine.cpu.carry());
}

TEST_CASE("S2000: the pitch of F", "[amis2000]") {
  Machine machine({0x7F, 0x28, 0xC2}); // LAI 15; the pitch; JMP 2
  int cycles = 0;
  while (!machine.board.f) {
    cycles += machine.run(1);
  }
  CHECK(cycles == 16 * 64); // it had begun with 0
  cycles = 0;
  while (machine.board.f) {
    cycles += machine.run(1);
  }
  CHECK(cycles == 64);
}

TEST_CASE("S2000 is listed", "[amis2000]") {
  CHECK(disassemble_amis2000(0, 0x1B) == "DISN");
  CHECK(disassemble_amis2000(0, 0x22) == "STM 2");
  CHECK(disassemble_amis2000(0, 0x32) == "XCI 1");
  CHECK(disassemble_amis2000(0, 0x4D) == "LBEP 1");
  CHECK(disassemble_amis2000(0, 0x6D) == "PP 2");
  CHECK(disassemble_amis2000(0, 0x85) == "JMS 3C5");
  CHECK(disassemble_amis2000(0x601, 0xC1) == "JMP 601");
}
