// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/pic165x/pic165x.h"
#include "devices/cpu/pic165x/pic165x_disassembler.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>

namespace {

using vitrine::devices::disassemble_pic165x;
using vitrine::devices::Pic165x;
using vitrine::devices::Pic165xModel;

struct Board {
  std::array<std::uint8_t, 4> in{0xFF, 0xFF, 0xFF, 0xFF};
  std::array<std::uint8_t, 4> out{};
};
struct Link {
  Board* board;
  std::uint8_t port_in(int port) { return board->in[static_cast<std::size_t>(port)]; }
  void port_out(int port, std::uint8_t value) { board->out[static_cast<std::size_t>(port)] = value; }
  void instruction(std::uint16_t /*pc*/) {}
};

constexpr int kGoto = 0xA00;
constexpr int kMovlw = 0xC00;
constexpr int kToFile = 0x20;

struct Machine {
  std::array<std::uint8_t, Pic165x<Link>::kRomBytes> rom{};
  Board board;
  Pic165x<Link> cpu;

  explicit Machine(std::initializer_list<int> program, Pic165xModel model = Pic165xModel::Pic1650)
      : cpu(Link{&board}, model) {
    put(0, program);
    put(0x1FF, {kGoto});
    cpu.set_rom(rom);
    cpu.reset();
    run(1);
  }
  void put(std::size_t address, std::initializer_list<int> words) {
    for (const int word : words) {
      rom[address * 2] = static_cast<std::uint8_t>(word & 0xFF);
      rom[address * 2 + 1] = static_cast<std::uint8_t>(word >> 8);
      ++address;
    }
  }
  int run(int instructions, bool counts_cycles = false) {
    int cycles = 0;
    for (int count = 0; count < instructions; ++count) {
      cycles += cpu.step(counts_cycles);
    }
    return cycles;
  }
};

} // namespace

TEST_CASE("PIC1650 starts in its last word with its outputs high", "[pic165x]") {
  const Machine machine({0});
  CHECK(machine.cpu.pc() == 0);
  CHECK(machine.board.out == std::array<std::uint8_t, 4>{0xFF, 0xFF, 0xFF, 0xFF});
}

TEST_CASE("PIC1650 adds and subtracts with its flags", "[pic165x]") {
  // MOVLW 0F; MOVWF 10; MOVLW F1; ADDWF 10,F; MOVLW 01; SUBWF 10,W
  Machine machine({kMovlw | 0x0F, 0x030, kMovlw | 0xF1, 0x1F0, kMovlw | 0x01, 0x090});
  machine.run(4);
  CHECK(machine.cpu.ram()[0x10] == 0x00);
  CHECK(machine.cpu.status() == 0xFF); // zero, digit carry and carry; the bits above are always 1
  machine.run(2);
  CHECK(machine.cpu.w() == 0xFF);
  CHECK(machine.cpu.status() == 0xF8); // it borrowed twice, and the result isn't zero
}

TEST_CASE("PIC1650 rotates through the carry", "[pic165x]") {
  // MOVLW 81; MOVWF 10; RRF 10,F; RRF 10,F; RLF 10,W; SWAPF 10,W
  Machine machine({kMovlw | 0x81, 0x030, 0x330, 0x330, 0x350, 0x390});
  machine.run(4);
  CHECK(machine.cpu.ram()[0x10] == 0xA0);
  machine.run(1);
  CHECK(machine.cpu.w() == 0x40);
  CHECK((machine.cpu.status() & 1) == 1);
  machine.run(1);
  CHECK(machine.cpu.w() == 0x0A);
}

TEST_CASE("PIC1650 skips, calls and returns in the time that it takes", "[pic165x]") {
  // CLRF 10; DECFSZ 10,F; INCFSZ 10,F; NOP; CALL 40; NOP
  Machine machine({0x070, 0x2F0, 0x3F0, 0x000, 0x940, 0x000});
  machine.put(0x40, {0x941, 0x800 | 0x33});
  machine.put(0x41, {0x800 | 0x33});
  CHECK(machine.run(2) == 2);
  CHECK(machine.run(1) == 2); // FF becomes 0, and the NOP is skipped
  CHECK(machine.cpu.pc() == 4);
  CHECK(machine.run(2) == 4);
  CHECK(machine.run(1) == 2);
  CHECK(machine.cpu.w() == 0x33);
  CHECK(machine.cpu.pc() == 0x41);
  machine.run(1);
  CHECK(machine.cpu.pc() == 5);
}

TEST_CASE("PIC1650 jumps by its program counter's register", "[pic165x]") {
  // MOVLW 02; ADDWF PCL,F; NOP; NOP; RETLW 44
  Machine machine({kMovlw | 0x02, 0x1E2, 0x000, 0x000, 0x844});
  machine.run(1);
  CHECK(machine.run(1) == 2);
  CHECK(machine.cpu.pc() == 4);
}

TEST_CASE("PIC1650 reaches its registers through FSR", "[pic165x]") {
  // MOVLW 15; MOVWF FSR; MOVLW 5A; MOVWF 0; MOVF FSR,W; CLRF FSR; MOVF 0,W
  Machine machine({kMovlw | 0x15, 0x024, kMovlw | 0x5A, 0x020, 0x204, 0x064, 0x200});
  machine.run(5);
  CHECK(machine.cpu.ram()[0x15] == 0x5A);
  CHECK(machine.cpu.w() == 0xF5);
  machine.run(2);
  CHECK(machine.cpu.w() == 0);
}

TEST_CASE("PIC1650 reads its pins and PIC1655 its own outputs", "[pic165x]") {
  // MOVLW F0; MOVWF 6; MOVF 6,W; MOVF 5,W
  const auto program = {kMovlw | 0xF0, 0x026, 0x206, 0x205};
  Machine both(program);
  both.board.in = {0x3C, 0x3C, 0xFF, 0xFF};
  both.run(3);
  CHECK(both.board.out[1] == 0xF0);
  CHECK(both.cpu.w() == 0x30);
  both.run(1);
  CHECK(both.cpu.w() == 0x3C);

  Machine smaller(program, Pic165xModel::Pic1655);
  smaller.board.in = {0x3C, 0x3C, 0xFF, 0xFF};
  smaller.run(3);
  CHECK(smaller.cpu.w() == 0xF0);
  smaller.run(1);
  CHECK(smaller.cpu.w() == 0x0C);
}

TEST_CASE("PIC1650 has a fourth port where PIC1655 has memory", "[pic165x]") {
  const auto program = {kMovlw | 0x5A, 0x028};
  Machine both(program);
  both.run(2);
  CHECK(both.board.out[3] == 0x5A);
  Machine smaller(program, Pic165xModel::Pic1655);
  smaller.run(2);
  CHECK(smaller.cpu.ram()[8] == 0x5A);
}

TEST_CASE("PIC1650 counts edges on RTCC, or its own cycles", "[pic165x]") {
  Machine machine({0x061, 0x000, 0x000, 0x000, 0x000, 0x000});
  machine.run(3); // CLRF RTCC, and the two cycles in which it holds still
  machine.cpu.rtcc(true);
  machine.run(1);
  CHECK(machine.cpu.counter() == 0);
  machine.cpu.rtcc(false);
  machine.run(1);
  CHECK(machine.cpu.counter() == 1);

  Machine clocked({0x061, 0x000, 0x000, 0x000});
  clocked.run(4, true);
  CHECK(clocked.cpu.counter() == 2);
}

TEST_CASE("PIC1650 sets, clears and tests bits", "[pic165x]") {
  // CLRF 10; BSF 10,3; BTFSS 10,3; NOP; BCF 10,3; BTFSC 10,3; NOP
  Machine machine({0x070, 0x570, 0x770, 0x000, 0x470, 0x670, 0x000});
  machine.run(2);
  CHECK(machine.cpu.ram()[0x10] == 0x08);
  machine.run(1);
  CHECK(machine.cpu.pc() == 4);
  machine.run(2);
  CHECK(machine.cpu.ram()[0x10] == 0);
  CHECK(machine.cpu.pc() == 7);
}

TEST_CASE("PIC1650 is listed in the mnemonics it still has", "[pic165x]") {
  CHECK(disassemble_pic165x(0x000) == "NOP");
  CHECK(disassemble_pic165x(0x026) == "MOVWF 06");
  CHECK(disassemble_pic165x(0x040) == "CLRW");
  CHECK(disassemble_pic165x(0x090 | kToFile) == "SUBWF 10,F");
  CHECK(disassemble_pic165x(0x770) == "BTFSS 10,3");
  CHECK(disassemble_pic165x(0x940) == "CALL 040");
  CHECK(disassemble_pic165x(0xB12) == "GOTO 112");
  CHECK(disassemble_pic165x(0xE0F) == "ANDLW 0F");
}
