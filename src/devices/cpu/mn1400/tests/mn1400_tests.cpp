// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/mn1400/mn1400.h"
#include "devices/cpu/mn1400/mn1400_disassembler.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string_view>
#include <vector>

namespace {

using vitrine::devices::BerkeleyPla;
using vitrine::devices::disassemble_mn1400;
using vitrine::devices::kMn1400SmallPackage;
using vitrine::devices::Mn1400;
using vitrine::devices::Mn1400Model;
using vitrine::devices::Mn1400Pins;

struct Board {
  std::uint8_t a = 0;
  std::uint8_t b = 0;
  std::uint8_t sense = 0;
  std::uint16_t c = 0;
  std::uint8_t d = 0;
  std::uint8_t e = 0;
};
struct Link {
  Board* board;
  std::uint8_t a_in() { return board->a; }
  std::uint8_t b_in() { return board->b; }
  std::uint8_t sense_in() { return board->sense; }
  void c_out(std::uint16_t value) { board->c = value; }
  void d_out(std::uint8_t value) { board->d = value; }
  void e_out(std::uint8_t value) { board->e = value; }
  void instruction(std::uint16_t /*pc*/) {}
};

struct Machine {
  std::array<std::uint8_t, 0x800> rom{};
  Board board;
  Mn1400<Link> cpu;

  explicit Machine(std::initializer_list<int> program, Mn1400Model model = Mn1400Model::Mn1400,
                   const Mn1400Pins& pins = {})
      : cpu(Link{&board}, model, pins) {
    put(0, program);
    cpu.set_rom(rom);
    cpu.reset();
  }
  void put(std::size_t address, std::initializer_list<int> bytes) {
    for (const int byte : bytes) {
      rom[address++] = static_cast<std::uint8_t>(byte);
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

constexpr int kZero = 1;
constexpr int kCarry = 2;

} // namespace

TEST_CASE("MN1400 adds, compares and shifts with its flags", "[mn1400]") {
  // LI 9; AI 9; CI 2; LI 8; SL; CPL
  Machine machine({0x59, 0x89, 0x92, 0x58, 0x1E, 0x08});
  machine.run(2);
  CHECK(machine.cpu.a() == 2);
  CHECK(machine.cpu.status() == kCarry);
  machine.run(1);
  CHECK(machine.cpu.status() == (kZero | kCarry)); // equal, and nothing borrowed
  machine.run(2);
  CHECK(machine.cpu.a() == 0);
  CHECK(machine.cpu.status() == (kZero | kCarry));
  machine.run(1);
  CHECK(machine.cpu.a() == 15);
  CHECK(machine.cpu.status() == kCarry);
}

TEST_CASE("MN1400 walks through its memory", "[mn1400]") {
  // LX 2; LY 15; LI 7; STIC; LD 0; STD 1; LY 15; ICM; SM 1; RM 8; LDC
  Machine machine({0x32, 0x6F, 0x57, 0x0B, 0x20, 0x25, 0x6F, 0x2E, 0xB1, 0xC8, 0x0F});
  CHECK(machine.run(4) == 5);
  CHECK(machine.cpu.ram()[0x2F] == 7);
  CHECK(machine.cpu.y() == 0);
  CHECK(machine.cpu.status() == kZero);
  machine.run(2);
  CHECK(machine.cpu.ram()[1] == 0);
  CHECK(machine.run(5) == 9);
  CHECK(machine.cpu.a() == 1);
  CHECK(machine.cpu.y() == 14);
  CHECK(machine.cpu.ram().size() == 0x40);
}

TEST_CASE("MN1400 branches in its page and calls anywhere", "[mn1400]") {
  Machine machine({0x4B, 0xFE, 0x3B, 0x40}); // CAL 3FE; BS0 40
  machine.put(0x3FE, {0xE2, 0xF0});          // BNZ 3F0, which ends with the page
  machine.put(0x3F0, {0x1F});                // RET
  CHECK(machine.run(1) == 2);
  CHECK(machine.cpu.pc() == 0x3FE);
  machine.run(1);
  CHECK(machine.cpu.pc() == 0x3F0);
  machine.run(1);
  CHECK(machine.cpu.pc() == 2);
  machine.board.sense = 1;
  machine.run(1);
  CHECK(machine.cpu.pc() == 0x40);
}

TEST_CASE("MN1400 drives D through its array", "[mn1400]") {
  // LI 1; OTD; SP; OTD; LY 7; SCO; LY 1; SCO; RCO; OTIE 6
  const auto program = {0x51, 0x12, 0x2B, 0x12, 0x67, 0x17, 0x61, 0x17, 0x16, 0xF6};
  constexpr std::string_view kArray = ".i 5\n.o 8\n1---- 10000000\n----1 01000000\n.e\n";
  const BerkeleyPla array(std::vector<std::uint8_t>(kArray.begin(), kArray.end()));

  Machine large(program);
  large.cpu.set_outputs(array);
  large.run(2);
  CHECK(large.board.d == 0xFD); // the first output has the second pad, low when it is on
  large.run(2);
  CHECK(large.board.d == 0xF5);
  large.run(4);
  CHECK(large.board.c == 0x82);
  large.run(2);
  CHECK(large.board.c == 0x80);
  CHECK(large.board.e == 6);

  Machine small(program, Mn1400Model::Mn1400, kMn1400SmallPackage);
  small.cpu.set_outputs(array);
  small.run(2);
  CHECK(small.board.d == 0x0E);
  small.run(2);
  CHECK(small.board.d == 0x0A);
  small.run(4);
  CHECK(small.board.c == 0x80); // C1 has no pin
}

TEST_CASE("MN1400 is listed", "[mn1400]") {
  CHECK(disassemble_mn1400(0, 0x00, 0) == "NOP");
  CHECK(disassemble_mn1400(0, 0x22, 0) == "LD 2");
  CHECK(disassemble_mn1400(0, 0x35, 0) == "LX 5");
  CHECK(disassemble_mn1400(0x123, 0x3B, 0x40) == "BS0 140");
  CHECK(disassemble_mn1400(0x123, 0xE6, 0x40) == "BNCZ 140");
  CHECK(disassemble_mn1400(0, 0x4B, 0xFE) == "CAL 3FE");
  CHECK(disassemble_mn1400(0, 0xDC, 0) == "TB 12");
  CHECK(disassemble_mn1400(0, 0xF6, 0) == "OTIE 6");
}
