// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/mm5799/mm5799.h"
#include "devices/cpu/mm5799/mm5799_disassembler.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <set>
#include <string_view>
#include <vector>

namespace {

using vitrine::devices::BerkeleyPla;
using vitrine::devices::disassemble_mm5799;
using vitrine::devices::Mm5799;
using vitrine::devices::mm5799_next_place;
using vitrine::devices::Mm5799Options;

struct Board {
  std::uint8_t k = 0;
  bool inb = false;
  std::uint8_t digits = 0;
  std::uint8_t segments = 0;
  std::uint8_t f = 0;
  bool blank = false;
};
struct Link {
  Board* board;
  std::uint8_t k_in() { return board->k; }
  bool inb_in() { return board->inb; }
  std::uint8_t f_in(std::uint8_t f) { return f; }
  bool do3_in(bool held) { return held; }
  bool si_in() { return false; }
  void digits_out(std::uint8_t value) { board->digits = value; }
  void segments_out(std::uint8_t value) { board->segments = value; }
  void f_out(std::uint8_t value) { board->f = value; }
  void blank_out(bool level) { board->blank = level; }
  void instruction(std::uint16_t /*pc*/) {}
};

struct Machine {
  std::array<std::uint8_t, Mm5799<Link>::kRomBytes> rom{};
  Board board;
  Mm5799<Link> cpu;

  explicit Machine(std::initializer_list<int> program, const Mm5799Options& options = {}) : cpu(Link{&board}, options) {
    put(0, program);
    cpu.set_rom(rom);
    cpu.reset();
  }
  // In the order that a page runs in, from its first place on.
  void put(std::size_t page, std::initializer_list<int> bytes) {
    std::uint16_t place = 0;
    for (const int byte : bytes) {
      rom[page + place] = static_cast<std::uint8_t>(byte);
      place = mm5799_next_place(place);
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

TEST_CASE("MM5799 goes through every place of a page", "[mm5799]") {
  std::set<int> places;
  std::uint16_t place = 0;
  for (int count = 0; count < 64; ++count) {
    places.insert(place);
    place = mm5799_next_place(place);
  }
  CHECK(places.size() == 64);
  CHECK(place == 0);
}

TEST_CASE("MM5799 adds and skips", "[mm5799]") {
  // ADX 9 (skips NOP); LB 0,15; EXC 0 (A is 0); ADX 8, NOP; ADD (17: carry), RSC; ADX 6
  Machine machine({0x59, 0x00, 0x0F, 0x07, 0x58, 0x00, 0x02, 0x23, 0x56});
  CHECK(machine.run(2) == 2);
  CHECK(machine.cpu.a() == 9);
  machine.run(2);
  CHECK(machine.cpu.ram()[15] == 9);
  machine.run(3);
  CHECK(machine.cpu.a() == 1);
  CHECK(machine.cpu.carry());
  machine.run(2);
  CHECK_FALSE(machine.cpu.carry());
  CHECK(machine.cpu.a() == 7);
}

TEST_CASE("MM5799 takes only the first of several LB", "[mm5799]") {
  // LB 1,10; LB 2,12; LM 5; BTA; HXBR
  Machine machine({0x1A, 0x2C, 0x75, 0x43, 0x01}, {.twelve_digits = true, .lb_10 = 5});
  machine.run(3);
  CHECK(machine.cpu.ram()[0x15] == 5);
  machine.run(2);
  CHECK(machine.cpu.a() == 6);
  CHECK(machine.cpu.h() == 1);
}

TEST_CASE("MM5799 has its memory in two layouts", "[mm5799]") {
  // LBL 5,9; LM 7; LBL 5,1; MTA; LBL 0,2; LM 3; LBL 0,2; MTA
  const auto program = {0x13, 0x59, 0x77, 0x13, 0x51, 0x06, 0x13, 0x02, 0x73, 0x13, 0x02, 0x06};
  Machine sixteen(program);
  CHECK(sixteen.run(4) == 6);
  CHECK(sixteen.cpu.a() == 7); // the last rows have eight digits, twice
  sixteen.run(4);
  CHECK(sixteen.cpu.a() == 3);
  Machine twelve(program, {.twelve_digits = true});
  twelve.run(4);
  CHECK(twelve.cpu.a() == 0);
  twelve.run(4);
  CHECK(twelve.cpu.a() == 0); // the first four digits of a row aren't there
}

TEST_CASE("MM5799 calls the last page, and long calls reach any", "[mm5799]") {
  Machine machine({0x80, 0x60, 0x80, 0x00}); // CALL 00; LG 780
  machine.put(0x7C0 - 0x200, {0x41});        // RETS, which skips the first of the LG's instruction
  CHECK(machine.run(1) == 1);
  CHECK(machine.cpu.pc() == 0x7C0);
  machine.run(1);
  CHECK(machine.cpu.pc() == mm5799_next_place(0));
  CHECK(machine.run(1) == 2); // skipped, with its second byte
  CHECK((machine.cpu.pc() & 0x7C0) == 0);

  Machine far({0x61, 0x80}); // LGCALL 740
  far.run(1);
  CHECK(far.cpu.pc() == 0x740);
}

TEST_CASE("MM5799 shows a figure, and blanks after a digit", "[mm5799]") {
  // DSPS; SC; LB 0,14; BTD; NOP; NOP
  Machine machine({0x11, 0x03, 0x0E, 0x25, 0x00, 0x00});
  constexpr std::string_view kArray = ".i 4\n.o 7\n1000 0000001\n.e\n"; // what 0 leaves dark
  machine.cpu.set_figures(BerkeleyPla(std::vector<std::uint8_t>(kArray.begin(), kArray.end())));
  machine.run(1);
  CHECK(machine.board.segments == 0xBF); // and Sp, without a carry
  machine.run(3);
  CHECK(machine.board.digits == 1);
  CHECK(machine.board.blank);
  machine.run(1);
  CHECK_FALSE(machine.board.blank);
  machine.run(1);
  CHECK(machine.board.blank);
}

TEST_CASE("MM5799 sets its flags one by one and reads its pins", "[mm5799]") {
  // LDF: F2 high, F1 as it was; TF 2, NOP; READ; TKB, NOP; TIN, NOP
  Machine machine({0x33, 0xF3, 0x14, 0x00, 0x34, 0x15, 0x00, 0x35, 0x00});
  machine.board.k = 6;
  machine.run(1);
  CHECK(machine.board.f == 2);
  machine.run(3);
  CHECK(machine.cpu.a() == 6);
  machine.run(1);
  const auto before = machine.cpu.pc();
  machine.run(1); // skipped, since a key is down
  CHECK(machine.cpu.pc() != before);
}

TEST_CASE("MM5799 is listed in National's mnemonics", "[mm5799]") {
  CHECK(disassemble_mm5799(0x00, 0) == "NOP");
  CHECK(disassemble_mm5799(0x25, 0) == "BTD");
  CHECK(disassemble_mm5799(0x13, 0x5C) == "LBL 5,12");
  CHECK(disassemble_mm5799(0x2C, 0) == "LB 2,12");
  CHECK(disassemble_mm5799(0x19, 0) == "EXC+ 1");
  CHECK(disassemble_mm5799(0x4B, 0) == "RSM 4");
  CHECK(disassemble_mm5799(0x56, 0) == "ADX 6");
  CHECK(disassemble_mm5799(0x61, 0x80) == "LGCALL 740");
  CHECK(disassemble_mm5799(0x60, 0xC5) == "LG 7C5");
  CHECK(disassemble_mm5799(0xC5, 0) == "GO 05");
}
