// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/lc86k/lc86k.h"
#include "devices/cpu/lc86k/lc86k_disassembler.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

namespace {

using vitrine::devices::Lc86kSample;

// Programs in RAM, and plain registers around the processor.
struct Board {
  using Cpu = vitrine::devices::Lc86k<Board>;

  Board(std::initializer_list<std::uint8_t> program) {
    std::ranges::copy(program, memory.begin());
    cpu.power_on();
  }
  std::uint8_t lc86k_fetch(std::uint16_t address) { return memory[address]; }
  std::uint8_t lc86k_table(std::uint16_t address) { return memory[address]; }
  std::uint8_t lc86k_flash_read(std::uint16_t address) { return static_cast<std::uint8_t>(address >> 8); }
  void lc86k_flash_write(std::uint16_t address, std::uint8_t value) { flash = address * 256U + value; }
  std::uint8_t lc86k_read(std::uint16_t address) { return registers[address & 0xFF]; }
  std::uint8_t lc86k_look(std::uint16_t address) const { return registers[address & 0xFF]; }
  std::uint8_t lc86k_latch(std::uint16_t address) const { return registers[address & 0xFF]; }
  void lc86k_write(std::uint16_t address, std::uint8_t value) { registers[address & 0xFF] = value; }
  bool lc86k_test_and_clear(std::uint16_t address, std::uint8_t mask) {
    const bool set = (registers[address & 0xFF] & mask) != 0;
    registers[address & 0xFF] = static_cast<std::uint8_t>(registers[address & 0xFF] & ~mask);
    return set;
  }
  static Lc86kSample lc86k_sample(std::uint16_t /*address*/, bool /*branch*/) { return Lc86kSample::Late; }
  void lc86k_cycle() { ++cycles; }
  void lc86k_far_jump(std::uint16_t from) { jumped_from = from; }
  std::uint16_t lc86k_requests() const { return requests; }

  void run(int steps) {
    for (int step = 0; step < steps; ++step) {
      cpu.step();
    }
  }
  [[nodiscard]] unsigned a() const { return cpu.look(0x100); }
  [[nodiscard]] unsigned b() const { return cpu.look(0x102); }
  [[nodiscard]] unsigned c() const { return cpu.look(0x103); }

  std::array<std::uint8_t, 0x10000> memory{};
  std::array<std::uint8_t, 0x100> registers{};
  unsigned flash = 0;
  int cycles = 0;
  int jumped_from = -1;
  std::uint16_t requests = 0;
  Cpu cpu{*this};
};

constexpr unsigned kCarry = 0x80, kHalf = 0x40, kOverflow = 4, kParity = 1;

} // namespace

TEST_CASE("LC86K: sums and their flags", "[lc86k]") {
  Board board{0x23, 0x00, 0x7F, 0x81, 0x01, // mov #7Fh, acc; add #1
              0x81, 0x80,                   // add #80h
              0xB1, 0x00};                  // subc #0
  board.run(2);
  CHECK(board.a() == 0x80);
  CHECK(board.cpu.psw() == (kHalf | kOverflow | kParity));
  board.run(1);
  CHECK(board.a() == 0);
  CHECK(board.cpu.psw() == (kCarry | kOverflow));
  board.run(1); // the carry is borrowed
  CHECK(board.a() == 0xFF);
  CHECK(board.cpu.psw() == (kCarry | kHalf));
}

TEST_CASE("LC86K: products and quotients", "[lc86k]") {
  Board board{0x23, 0x00, 0x12, 0x23, 0x03, 0x34, 0x23, 0x02, 0x56, 0x30, // 1234h by 56h
              0x40,                                                       // and back by what is in B
              0x23, 0x02, 0x00, 0x40};                                    // by nought
  board.run(4);
  CHECK(board.b() == 0x06);
  CHECK(board.a() == 0x1D);
  CHECK(board.c() == 0x78);
  CHECK((board.cpu.psw() & (kCarry | kOverflow)) == kOverflow);
  CHECK(board.cycles == 3 * 2 + 7);
  board.run(1); // 1D78h by 6
  CHECK(board.a() * 256 + board.c() == 0x1D78 / 6);
  CHECK(board.b() == 0x1D78 % 6);
  board.run(2);
  CHECK(board.a() * 256 + board.c() == 0xFFFF);
  CHECK(board.b() == 0x1D78 / 6 % 256);
}

TEST_CASE("LC86K: pointers reach the RAM's bank and the registers", "[lc86k]") {
  Board board{0x22, 0x01, 0x20, 0x22, 0x02, 0x44, // mov #20h, 001h; mov #44h, 002h
              0x25, 0xAB, 0x26, 0xCD,             // mov #ABh, @r1; mov #CDh, @r2
              0x23, 0x01, 0x0A,                   // the second bank, and the second four pointers
              0x22, 0x05, 0x30, 0x25, 0xEF};
  board.run(4);
  CHECK(board.cpu.ram()[0x20] == 0xAB);
  CHECK(board.registers[0x44] == 0xCD);
  board.run(3);
  CHECK(board.cpu.ram()[0x105] == 0x30);
  CHECK(board.cpu.ram()[0x130] == 0xEF);
}

TEST_CASE("LC86K: calls, long, short and by a distance", "[lc86k]") {
  Board board{0x20, 0x01, 0x00}; // callf 0100h
  board.memory[0x100] = 0x0D;    // call 0523h
  board.memory[0x101] = 0x23;
  board.memory[0x523] = 0x10; // callr, 0200h bytes on from its last byte
  board.memory[0x524] = 0x00;
  board.memory[0x525] = 0x02;
  board.memory[0x725] = 0xA0; // ret
  board.memory[0x526] = 0x21; // jmpf 1234h
  board.memory[0x527] = 0x12;
  board.memory[0x528] = 0x34;
  board.run(3);
  CHECK(board.cpu.pc() == 0x725);
  CHECK(board.cpu.sp() == 0x85);
  CHECK(board.cpu.ram()[0x80] == 0x03); // the low byte goes first
  CHECK(board.cpu.ram()[0x81] == 0x00);
  board.run(2);
  CHECK(board.cpu.pc() == 0x1234);
  CHECK(board.jumped_from == 0x526);
}

TEST_CASE("LC86K: comparisons and branches", "[lc86k]") {
  Board board{0x41, 0x05, 0x10, // bne #5, 0013h
              0x00};            //
  board.memory[0x13] = 0x68;    // bp 010h, 0, itself
  board.memory[0x14] = 0x10;
  board.memory[0x15] = 0xFD;
  board.memory[0x16] = 0x52; // dbnz 010h, itself
  board.memory[0x17] = 0x10;
  board.memory[0x18] = 0xFD;
  board.run(1);
  CHECK(board.cpu.pc() == 0x13);
  CHECK((board.cpu.psw() & kCarry) != 0); // 0 is less than 5
  board.run(1);
  CHECK(board.cpu.pc() == 0x16);
  board.cpu.ram()[0x10] = 3;
  board.run(3);
  CHECK(board.cpu.pc() == 0x19);
}

TEST_CASE("LC86K: interrupts by their levels", "[lc86k]") {
  Board board{0x23, 0x08, 0x83, 0x00, 0x00, 0x00}; // mov #83h, ie: both first ones are ordinary
  board.memory[0x23] = 0xB0;                       // reti; everything else is nop
  board.requests = 4;
  board.run(1); // nothing gets in right after a write to IE
  CHECK(board.cpu.pc() == 3);
  board.run(1);
  CHECK(board.cpu.pc() == 0x13);
  CHECK(board.cpu.take_entered());
  board.run(1); // of the same level: waits
  CHECK(board.cpu.pc() == 0x14);
  board.cpu.write(0x109, 0x04); // the fifth is high
  board.requests = 0x14;
  board.run(1); // this one comes after a write
  CHECK(board.cpu.pc() == 0x15);
  board.run(1);
  CHECK(board.cpu.pc() == 0x23);
  board.requests = 0;
  board.run(1);
  CHECK(board.cpu.pc() == 0x16);
}

TEST_CASE("LC86K: a request ends the waiting", "[lc86k]") {
  Board board{0xF8, 0x07}; // set1 pcon, 0
  board.cpu.write(0x108, 0x80);
  board.run(5);
  CHECK(board.cpu.pc() == 2);
  board.requests = 8;
  board.run(1);
  CHECK(board.cpu.pc() == 0x1B);
  CHECK((board.cpu.look(0x107) & 1) == 0);
}

TEST_CASE("LC86K: a state takes it all", "[lc86k]") {
  Board board{0x23, 0x00, 0x12, 0x61, 0x00, 0x81, 0x01};
  board.run(2);
  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  board.cpu.sync_state(writer);
  board.run(1);
  CHECK(board.a() == 0x13);
  auto reader = vitrine::emu::StateArchive::reader(saved);
  board.cpu.sync_state(reader);
  CHECK(board.a() == 0x12);
  CHECK(board.cpu.pc() == 5);
  CHECK(board.cpu.sp() == 0x80);
}

TEST_CASE("LC86K: the listing", "[lc86k]") {
  struct Line {
    std::array<std::uint8_t, 3> code;
    const char* text;
    int length;
  };
  for (const Line& line :
       {Line{{0x23, 0x0E, 0xA1}, "mov #$A1, $10E", 3}, Line{{0x27, 0x55, 0x00}, "mov #$55, @r3", 2},
        Line{{0x35, 0x01, 0xFC}, "be @r1, #$01, $0FFF", 3}, Line{{0x33, 0x02, 0x00}, "be $102, $1003", 3},
        Line{{0xFA, 0x4E, 0x00}, "set1 $14E, 2", 2}, Line{{0x7F, 0x5C, 0x02}, "bp $15C, 7, $1005", 3},
        Line{{0x38, 0x34, 0x00}, "jmp $1834", 2}, Line{{0x11, 0xFE, 0xFF}, "brf $1000", 3},
        Line{{0x81, 0x10, 0x00}, "add #$10", 2}, Line{{0xC1, 0x00, 0x00}, "ldc", 1}}) {
    const auto shown = vitrine::devices::lc86k_disassemble(0x1000, line.code);
    CHECK(shown.text == line.text);
    CHECK(shown.length == line.length);
  }
  for (unsigned op = 0; op < 256; ++op) { // the listing and the processor agree on every length
    const auto shown = vitrine::devices::lc86k_disassemble(0, {static_cast<std::uint8_t>(op), 0, 0});
    CHECK(shown.length == Board::Cpu::length(static_cast<std::uint8_t>(op)));
  }
}
