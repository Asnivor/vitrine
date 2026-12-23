// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/cop400/cop400_disassembler.h"
#include "devices/cpu/cop400/cop420.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <initializer_list>
#include <string>

namespace {

using vitrine::devices::Cop420;
using vitrine::devices::disassemble_cop420;

struct Board {
  std::uint8_t g_in = 0x0F;
  std::uint8_t in = 0x0F;
  std::uint8_t d = 0xFF;
  bool si = false;
  std::string sent;

  std::uint8_t read_g() { return g_in; }
  std::uint8_t read_in() { return in; }
  std::uint8_t read_l() { return 0x5A; }
  bool read_si() { return si; }
  void write_g(std::uint8_t /*value*/) {}
  void write_d(std::uint8_t value) { d = value; }
  void clock_out(bool so) { sent += so ? '1' : '0'; }
  void instruction(std::uint16_t /*pc*/) {}
};

struct Machine {
  std::array<std::uint8_t, 0x400> rom{};
  Board board;
  Cop420<Board> cpu{board, rom};

  explicit Machine(std::initializer_list<int> program, std::size_t at = 0) {
    rom.fill(0x44);
    put(program, at);
    cpu.power_on();
  }
  void put(std::initializer_list<int> program, std::size_t at) {
    std::ranges::transform(program, rom.begin() + static_cast<std::ptrdiff_t>(at),
                           [](int value) { return static_cast<std::uint8_t>(value); });
  }
  void run(int cycles) {
    for (int count = 0; count < cycles; ++count) {
      cpu.step();
    }
  }
};

} // namespace

TEST_CASE("COP420 adds with carry and skips", "[cop400]") {
  // CLRA; AISC 9; LBI 0,9; X; CLRA; AISC 8; ASC; (skipped) JMP; NOP
  Machine machine({0x00, 0x59, 0x08, 0x06, 0x00, 0x58, 0x30, 0x61, 0x00, 0x44});
  machine.run(7);
  CHECK(machine.cpu.a() == 1);
  CHECK(machine.cpu.carry());
  machine.run(2); // both bytes of what is skipped take their time
  CHECK(machine.cpu.pc() == 9);
}

TEST_CASE("COP420 takes the first of several LBIs", "[cop400]") {
  Machine machine({0x08, 0x19, 0x33, 0xAF, 0x44, 0x19});
  machine.run(5);
  CHECK(machine.cpu.b() == 0x09);
  machine.run(1);
  CHECK(machine.cpu.b() == 0x1A);
}

TEST_CASE("COP420 exchanges and walks memory", "[cop400]") {
  // LBI 1,15; STII 5; LBI 1,15; CLRA; XIS 1; (skipped) CLRA; NOP
  Machine machine({0x1E, 0x75, 0x44, 0x1E, 0x00, 0x14, 0x00, 0x44});
  machine.run(6);
  CHECK(machine.cpu.a() == 5);
  CHECK(machine.cpu.b() == 0x00);
  CHECK(machine.cpu.ram()[0x1F] == 0);
  machine.run(2);
  CHECK(machine.cpu.a() == 5);
}

TEST_CASE("COP420 calls, returns and jumps through the ROM", "[cop400]") {
  SECTION("JSRP and RETSK") {
    Machine machine({0x81, 0x00, 0x44});
    machine.put({0x49}, 0x81);
    machine.run(3);
    CHECK(machine.cpu.pc() == 2);
  }
  SECTION("JID") {
    Machine machine({0x00, 0x52, 0x08, 0x74, 0x44, 0x08, 0xFF});
    machine.put({0x33}, 0x20 | 0x04);
    machine.run(6);
    // the digit the LBI chose holds 4, and A 2
    machine.run(2);
    CHECK(machine.cpu.pc() == 0x33);
  }
  SECTION("LQID keeps its place") {
    Machine machine({0x00, 0x52, 0x08, 0x74, 0x44, 0x08, 0xBF});
    machine.put({0xC7}, 0x24);
    machine.run(8);
    CHECK(machine.cpu.q() == 0xC7);
    CHECK(machine.cpu.pc() == 7);
  }
}

TEST_CASE("COP420 shifts its serial register out", "[cop400]") {
  // LEI 8; CLRA; AISC 10; SC; XAS
  Machine machine({0x33, 0x68, 0x00, 0x5A, 0x22, 0x4F});
  machine.run(6);
  machine.board.sent.clear();
  machine.run(4);
  CHECK(machine.board.sent == "1010");
}

TEST_CASE("COP420 counts falling edges in counter mode", "[cop400]") {
  Machine machine({0x33, 0x61, 0x00, 0x55, 0x4F});
  machine.run(6);
  CHECK(machine.cpu.sio() == 5);
  for (int pulse = 0; pulse < 3; ++pulse) {
    machine.board.si = true;
    machine.run(2);
    machine.board.si = false;
    machine.run(2);
  }
  CHECK(machine.cpu.sio() == 2);
}

TEST_CASE("COP420 interrupts on IN1 and speaks to a host", "[cop400]") {
  Machine machine({0x33, 0x62});
  machine.run(4);
  machine.board.in = 0x0D;
  machine.run(3);
  CHECK(machine.cpu.pc() >= 0x0FF);
  CHECK((machine.cpu.enable() & Cop420<Board>::kInterrupt) == 0);

  machine.cpu.host_write(0x9C);
  CHECK(machine.cpu.q() == 0x9C);
  CHECK((machine.cpu.g() & 1) == 0);
}

TEST_CASE("COP420 counts time in 1024 cycles", "[cop400]") {
  Machine machine({0x41, 0x44, 0x41, 0x60, 0x02, 0x00, 0x55});
  machine.run(1024);
  CHECK(machine.cpu.a() == 0);
  machine.run(8);
  CHECK(machine.cpu.a() == 5);
}

TEST_CASE("COP420 disassembly", "[cop400]") {
  const std::array<std::uint8_t, 12> rom = {0x69, 0x23, 0x33, 0x3C, 0x0E, 0xC5, 0x85, 0xFF, 0x23, 0x9A, 0x37, 0x5F};
  CHECK(disassemble_cop420(rom, 0).text == "JSR &123");
  CHECK(disassemble_cop420(rom, 2).text == "CAMQ");
  CHECK(disassemble_cop420(rom, 2).length == 2);
  CHECK(disassemble_cop420(rom, 4).text == "LBI 0,15");
  CHECK(disassemble_cop420(rom, 5).text == "JP &005");
  CHECK(disassemble_cop420(rom, 6).text == "JSRP &085");
  CHECK(disassemble_cop420(rom, 7).text == "JID");
  CHECK(disassemble_cop420(rom, 8).text == "XAD 1,10");
  CHECK(disassemble_cop420(rom, 10).text == "XDS 3");
  CHECK(disassemble_cop420(rom, 11).text == "AISC 15");
}
