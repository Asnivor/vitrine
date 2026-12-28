// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Sharp's four-bit processors for liquid crystal displays, against Sharp's data sheets.

#include "devices/cpu/sm510/sm510.h"
#include "devices/cpu/sm510/sm510_disassembler.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>

namespace {

using namespace vitrine::devices;
using Model = Sm510Model;

struct Pins {
  std::uint8_t k = 0;
  bool ba = true;
  bool b = true;
  std::uint8_t s = 0;
  std::uint8_t r = 0;
  int changes = 0;
  int ticks = 0;

  void instruction_start(std::uint16_t /*address*/) {}
  [[nodiscard]] std::uint8_t read_k() const { return k; }
  [[nodiscard]] bool read_ba() const { return ba; }
  [[nodiscard]] bool read_b() const { return b; }
  void write_s(std::uint8_t lines) { s = lines; }
  void write_r(std::uint8_t lines) {
    r = lines;
    ++changes;
  }
  void tick() { ++ticks; }
};
using Cpu = Sm510<Pins>;

// A chip's program, written in the order that it runs in.
class Program {
public:
  explicit Program(Model model) : model_(model), rom_(Cpu::rom_size(model)), melody_(Cpu::melody_size(model)) {}

  Program& at(std::size_t page, std::initializer_list<int> code) {
    std::uint16_t place = 0;
    for (const int byte : code) {
      rom_[page * 64 + place] = static_cast<std::uint8_t>(byte);
      place = sm510_next_place(place);
    }
    return *this;
  }
  Program& melody(std::initializer_list<int> steps) {
    std::size_t at = 0;
    for (const int step : steps) {
      melody_[at++] = static_cast<std::uint8_t>(step);
    }
    return *this;
  }
  [[nodiscard]] Cpu chip(Pins& pins, int sound_bit = Cpu::kDirect) const {
    Cpu cpu(pins, model_, rom_, melody_, sound_bit);
    cpu.power_on();
    return cpu;
  }

private:
  Model model_;
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> melody_;
};

void run(Cpu& cpu, int instructions) {
  for (int count = 0; count < instructions; ++count) {
    cpu.step();
  }
}

constexpr std::size_t kStart = 0x37;   // the SM510's first page: chapter 3, page 7
constexpr std::size_t kStart5a = 0x0F; // the SM5A's
constexpr std::size_t kAwake = 0x10;   // where the SM510 wakes

} // namespace

TEST_CASE("SM510: the program counter visits 63 places and then the first", "[sm510]") {
  std::set<std::uint16_t> seen;
  std::uint16_t place = 0;
  for (int count = 0; count < 63; ++count) {
    CHECK(seen.insert(place).second);
    place = sm510_next_place(place);
  }
  CHECK(place == 0);
  CHECK(seen.count(0x3F) == 0);
}

TEST_CASE("SM510: a program of the wrong size is refused", "[sm510]") {
  Pins pins;
  CHECK_THROWS_AS(Cpu(pins, Model::Sm510, std::vector<std::uint8_t>(0x740), {}, 2), std::runtime_error);
  CHECK_THROWS_AS(Cpu(pins, Model::Sm511, std::vector<std::uint8_t>(0x1000), {}, 2), std::runtime_error);
}

TEST_CASE("SM510: the accumulator, the memory and the carry", "[sm510]") {
  Pins pins;
  // LBL 25; LAX 7; LAX 3; EXC 0; LAX 9; ADD; SC; ADD11; RC; ROT; ROT
  auto cpu = Program(Model::Sm510)
                 .at(kStart, {0x5F, 0x25, 0x27, 0x23, 0x10, 0x29, 0x08, 0x67, 0x09, 0x00, 0x66, 0x6B, 0x6B})
                 .chip(pins);
  run(cpu, 4);
  CHECK(cpu.ram_address() == 0x25);
  CHECK(cpu.ram()[0x25] == 7); // the second LAX of a row does nothing
  run(cpu, 2);
  CHECK(cpu.accumulator() == 0); // 9 + 7
  run(cpu, 2);
  CHECK(cpu.accumulator() == 8); // and 7 and the carry
  CHECK_FALSE(cpu.carry());
  run(cpu, 3);
  CHECK(cpu.accumulator() == 4);
  run(cpu, 1);
  CHECK(cpu.accumulator() == 2);
}

TEST_CASE("SM510: ADX skips with its carry, but not when it corrects a decimal", "[sm510]") {
  Pins pins;
  // LAX 8; ADX 9; (skipped LBL 11); ADX 10; ADX 10; LBL 22
  auto cpu = Program(Model::Sm510).at(kStart, {0x28, 0x39, 0x5F, 0x11, 0x3A, 0x3A, 0x5F, 0x22}).chip(pins);
  run(cpu, 3);
  CHECK(cpu.accumulator() == 1);
  CHECK(cpu.ram_address() == 0); // both of LBL's bytes went by
  run(cpu, 2);
  CHECK(cpu.accumulator() == 5);
  run(cpu, 1);
  CHECK(cpu.ram_address() == 0x22);
}

TEST_CASE("SM510: columns count and skip at the ends; SBM is for the next instruction alone", "[sm510]") {
  Pins pins;
  // LBL 0F; INCB; (skipped LAX 1); DECB; (skipped LAX 2); LAX 5; SBM; EXC 0; LAX 6; EXC 0
  auto cpu = Program(Model::Sm510)
                 .at(kStart, {0x5F, 0x0F, 0x64, 0x21, 0x6C, 0x22, 0x00, 0x25, 0x02, 0x10, 0x00, 0x26, 0x10})
                 .chip(pins);
  run(cpu, 6);
  CHECK(cpu.accumulator() == 0);
  CHECK(cpu.ram_address() == 0x0F);
  run(cpu, 6);
  CHECK(cpu.ram()[0x4F] == 5);
  CHECK(cpu.ram()[0x0F] == 6);
}

TEST_CASE("SM510: long jumps, calls through page 0 and two returns deep", "[sm510]") {
  Pins pins;
  Program program(Model::Sm510);
  program.at(0, {0x40});                // the table's first entry: chapter 1, page 4, place 0
  program.at(kStart, {0x71, 0x80});     // TL to chapter 2, page 1
  program.at(0x21, {0xC0, 0x27});       // TM 0; LAX 7
  program.at(0x14, {0x7D, 0x00, 0x6E}); // TML to chapter 0, page 1; RTN0
  program.at(0x01, {0x6F});             // RTN1
  auto cpu = program.chip(pins);
  run(cpu, 1);
  CHECK(cpu.next_address() == 0x21 * 64);
  run(cpu, 1);
  CHECK(cpu.next_address() == 0x14 * 64);
  run(cpu, 1);
  CHECK(cpu.next_address() == 0x01 * 64);
  run(cpu, 2); // RTN1, and RTN0 skipped
  run(cpu, 1);
  CHECK(cpu.accumulator() == 0);
}

TEST_CASE("SM510: a halt ends with a key or the second, on the page for it", "[sm510]") {
  Pins pins;
  Program program(Model::Sm510);
  program.at(kStart, {0x5D}).at(kAwake, {0x58, 0x5D, 0x5D}); // CEND; awake: TIS; CEND
  auto cpu = program.chip(pins);
  run(cpu, 101);
  CHECK(cpu.halted());
  CHECK(pins.ticks == 102);
  pins.k = 1;
  run(cpu, 1);
  CHECK_FALSE(cpu.halted());
  CHECK(cpu.next_address() == kAwake * 64);
  pins.k = 0;
  run(cpu, 3); // TIS skips, for no second is over
  REQUIRE(cpu.halted());
  const int before = pins.ticks;
  while (cpu.halted()) {
    cpu.step();
  }
  CHECK(before + 32768 > pins.ticks);
  CHECK(pins.ticks >= 32768);
}

TEST_CASE("SM510: sound from the divider, R2 the other way round", "[sm510]") {
  Pins pins;
  auto cpu =
      Program(Model::Sm510).at(kStart, {0x23, 0x61, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}).chip(pins, 2);
  run(cpu, 2);
  const int from = pins.changes;
  run(cpu, 4); // 8 periods
  CHECK(pins.changes == from + 2);
  CHECK((pins.r == 1 || pins.r == 2));
}

TEST_CASE("SM510: strobes, the pins BA and B, and keys", "[sm510]") {
  Pins pins;
  pins.b = false;
  pins.k = 0xA;
  // WS; WR; WS; TAL; (skipped WS); TB; KTA
  auto cpu = Program(Model::Sm510).at(kStart, {0x63, 0x62, 0x63, 0x5E, 0x63, 0x51, 0x6A}).chip(pins);
  run(cpu, 3);
  CHECK(pins.s == 5);
  run(cpu, 4);
  CHECK(pins.s == 5);
  CHECK(cpu.accumulator() == 0xA);
}

TEST_CASE("SM510: the display is the upper memory, and can be turned off", "[sm510]") {
  Pins pins;
  // LBL 63; SM 2; LBL 7F; SM 0; LAX 5; ATL; LAX 0; ATBP
  auto cpu = Program(Model::Sm510).at(kStart, {0x5F, 0x63, 0x0E, 0x5F, 0x7F, 0x0C, 0x25, 0x59, 0x20, 0x01}).chip(pins);
  run(cpu, 6);
  CHECK(cpu.segments('a', 2) == 0x0008);
  CHECK(cpu.segments('a', 0) == 0);
  CHECK(cpu.segments('b', 0) == 0x8000);
  CHECK(cpu.segments('s', 0) == 1);
  CHECK(cpu.segments('s', 1) == 0);
  CHECK(cpu.segments('s', 2) == 1);
  run(cpu, 2);
  CHECK(cpu.segments('b', 0) == 0);
  CHECK(cpu.segments('s', 0) == 0);
}

TEST_CASE("SM511: half speed until told otherwise, and the strobes wait for PTW", "[sm510]") {
  Pins pins;
  // WS; PTW; the fast clock; SKIP... (ROT)
  auto cpu = Program(Model::Sm511).at(kStart, {0x63, 0x6D, 0x60, 0x36, 0x00}).chip(pins);
  run(cpu, 1);
  CHECK(pins.ticks == 4);
  CHECK(pins.s == 0);
  run(cpu, 1);
  CHECK(pins.s == 1);
  run(cpu, 1);
  const int before = pins.ticks;
  run(cpu, 1);
  CHECK(pins.ticks == before + 2);
}

TEST_CASE("SM511: a melody plays its notes and stops", "[sm510]") {
  Pins pins;
  // PRE 0; SME; then on the spot: T to itself is a page's place 0, so page 0x20 loops
  Program program(Model::Sm511);
  program.at(kStart, {0x61, 0x00, 0x60, 0x31, 0x70, 0x80}).at(0x20, {0x80});
  program.melody({0x12, 0x01}); // the highest note in the upper octave, short; then the stop
  auto cpu = program.chip(pins);
  int periods = 0;
  while (periods < 4096) {
    const int before = pins.ticks;
    cpu.step();
    periods += pins.ticks - before;
  }
  // 16 steps of 128 periods, with a note of 7 + 8 + 8 + 8 periods; it changes four times... twice on, twice off
  CHECK(pins.changes > 100);
  const int changes = pins.changes;
  run(cpu, 1000);
  CHECK(pins.changes == changes);
}

TEST_CASE("SM5A: five rows of thirteen, and a column's skip at eight", "[sm510]") {
  Pins pins;
  // LBL 7F; LAX 6; EXC 0; LBL 07; INCB; (skipped LAX 1)
  auto cpu = Program(Model::Sm5a).at(kStart5a, {0x5F, 0x7F, 0x26, 0x10, 0x5F, 0x07, 0x64, 0x21}).chip(pins);
  run(cpu, 3);
  CHECK(cpu.ram()[0x4C] == 6);
  run(cpu, 3);
  CHECK(cpu.accumulator() == 0);
  CHECK(cpu.ram_address() == 0x08);
}

TEST_CASE("SM5A: jumps take their page from the stack, and calls go to page 0 of the upper half", "[sm510]") {
  Pins pins;
  Program program(Model::Sm5a);
  program.at(kStart5a, {0x72, 0x80});   // SSR 2; TR 0
  program.at(0x02, {0xC0, 0x74, 0xC0}); // TRS 0; SSR 4; TRS 0
  program.at(0x10, {0x6E});             // RTN0
  auto cpu = program.chip(pins);
  run(cpu, 2);
  CHECK(cpu.next_address() == 0x02 * 64);
  run(cpu, 1);
  CHECK(cpu.next_address() == 0x10 * 64);
  run(cpu, 1);
  CHECK(cpu.next_address() == 0x02 * 64 + sm510_next_place(0));
  run(cpu, 2);
  CHECK(cpu.next_address() == 0x04 * 64);
}

TEST_CASE("SM5A: the display is a shift register that is shown at once", "[sm510]") {
  Pins pins;
  // LAX 1; WS; WR; TW; DTW (the digit 1); PTW
  auto cpu = Program(Model::Sm5a).at(kStart5a, {0x21, 0x63, 0x62, 0x5C, 0x60, 0x5D, 0x59}).chip(pins);
  run(cpu, 3);
  CHECK(cpu.segments_o(7, 1) == 9);
  CHECK(cpu.segments_o(8, 1) == 1);
  CHECK(cpu.segments_o(7, 0) == 0);
  run(cpu, 1);
  CHECK(cpu.segments_o(7, 0) == 9);
  run(cpu, 3);
  CHECK(cpu.segments_o(8, 0) == 9); // the second half of a 1
  CHECK(cpu.segments_o(7, 0) == 1);
  CHECK(cpu.segments_o(6, 0) == 0);
}

TEST_CASE("SM510: a listing", "[sm510]") {
  CHECK(disassemble_sm510(Model::Sm510, 0x71, 0x80).text == "TL 840");
  CHECK(disassemble_sm510(Model::Sm510, 0x7D, 0x00).text == "TML 040");
  CHECK(disassemble_sm510(Model::Sm511, 0x69, 0x00).text == "TML 040");
  CHECK(disassemble_sm510(Model::Sm511, 0x60, 0x36).text == "CLKHI");
  CHECK(disassemble_sm510(Model::Sm511, 0x60, 0x36).length == 2);
  CHECK(disassemble_sm510(Model::Sm510, 0x60, 0).text == "ATFC");
  CHECK(disassemble_sm510(Model::Sm5a, 0x5E, 0).text == "CEND");
  CHECK(disassemble_sm510(Model::Sm5a, 0x73, 0).text == "SSR 3");
  CHECK(disassemble_sm510(Model::Sm5a, 0x73, 0).length == 1);
  CHECK(disassemble_sm510(Model::Sm510, 0x5F, 0x7A).text == "LBL 7A");
  CHECK(disassemble_sm510(Model::Sm510, 0x15, 0).text == "EXCI 1");
}
