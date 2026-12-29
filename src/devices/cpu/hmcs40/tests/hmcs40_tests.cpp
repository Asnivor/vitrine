// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Hitachi's four-bit processors of the HMCS40 family.

#include "devices/cpu/hmcs40/hmcs40.h"
#include "devices/cpu/hmcs40/hmcs40_disassembler.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <set>
#include <stdexcept>
#include <vector>

namespace {

using namespace vitrine::devices;
using Model = Hmcs40Model;

struct Pins {
  std::array<std::uint8_t, 8> outside{};
  std::uint16_t d_outside = 0;
  std::array<std::uint8_t, 8> r{};
  std::uint16_t d = 0;
  int ticks = 0;

  void instruction_start(std::uint16_t /*address*/) {}
  [[nodiscard]] std::uint8_t read_r(int port) const { return outside[static_cast<std::size_t>(port)]; }
  [[nodiscard]] std::uint16_t read_d() const { return d_outside; }
  void write_r(int port, std::uint8_t lines) { r[static_cast<std::size_t>(port)] = lines; }
  void write_d(std::uint16_t lines) { d = lines; }
  void tick() { ++ticks; }
};
using Cpu = Hmcs40<Pins>;

constexpr std::size_t kStart = 31; // the page that an HMCS44 or 45 starts in

// A chip's program, written in the order that it runs in.
class Program {
public:
  explicit Program(Model model = Model::Hmcs44) : model_(model), rom_(Cpu::rom_size(model)) {}

  Program& at(std::size_t page, std::initializer_list<int> code) {
    std::uint16_t place = 0x3F;
    for (const int word : code) {
      this->word(page * 64 + place, word);
      place = Cpu::following(place);
    }
    return *this;
  }
  Program& word(std::size_t address, int value) {
    rom_[2 * address] = static_cast<std::uint8_t>(value & 0xFF);
    rom_[2 * address + 1] = static_cast<std::uint8_t>(value >> 8);
    return *this;
  }
  [[nodiscard]] Cpu chip(Pins& pins) const {
    Cpu cpu(pins, model_, false, rom_);
    cpu.power_on();
    return cpu;
  }

private:
  Model model_;
  std::vector<std::uint8_t> rom_;
};

void steps(Cpu& cpu, int count) {
  for (int step = 0; step < count; ++step) {
    cpu.step();
  }
}

// The instructions with a nibble, whose bits stand the other way round.
constexpr int reversed(int nibble) {
  return (nibble & 1) << 3 | (nibble & 2) << 1 | (nibble & 4) >> 1 | (nibble & 8) >> 3;
}
constexpr int lai(int value) { return 0x070 | reversed(value); }
constexpr int lbi(int value) { return 0x160 | reversed(value); }
constexpr int lxi(int value) { return 0x140 | reversed(value); }
constexpr int lyi(int value) { return 0x150 | reversed(value); }
constexpr int lmiiy(int value) { return 0x010 | reversed(value); }
constexpr int ai(int value) { return 0x080 | reversed(value); }
constexpr int kAmc = 0x030;
constexpr int kSmc = 0x230;
constexpr int kDaa = 0x046;
constexpr int kSec = 0x04F;
constexpr int kRec = 0x04C;
constexpr int kLpu = 0x340;
constexpr int kBr = 0x1C0;
constexpr int kCal = 0x3C0;
constexpr int kRtn = 0x3A7;
constexpr int kRtni = 0x3A4;
constexpr int kSeie = 0x0A4;
constexpr int kReif0 = 0x2A2;
constexpr int kRetf = 0x2A5;

} // namespace

TEST_CASE("HMCS40: a page runs through all its places once", "[hmcs40]") {
  std::set<std::uint16_t> seen;
  std::uint16_t place = 0x7FF;
  for (int step = 0; step < 64; ++step) {
    seen.insert(place);
    CHECK((place & ~0x3F) == 0x7C0);
    place = Cpu::following(place);
  }
  CHECK(seen.size() == 64);
  CHECK(place == 0x7FF);
}

TEST_CASE("HMCS40: a program has the size that its chip has", "[hmcs40]") {
  Pins pins;
  const std::vector<std::uint8_t> rom(0x1100);
  CHECK_NOTHROW(Cpu(pins, Model::Hmcs45, false, rom));
  CHECK_THROWS_AS(Cpu(pins, Model::Hmcs43, false, rom), std::runtime_error);
}

TEST_CASE("HMCS40: sums and their decimal corrections", "[hmcs40]") {
  Pins pins;
  // 7 + 9 with a carry is 17: 7 and a carry
  auto cpu = Program().at(kStart, {lxi(0), lyi(0), lmiiy(9), lyi(0), lai(7), kSec, kAmc, kDaa}).chip(pins);
  steps(cpu, 7);
  CHECK(cpu.a() == 1);
  CHECK(cpu.carry());
  CHECK(cpu.status());
  steps(cpu, 1);
  CHECK(cpu.a() == 7);
  CHECK(cpu.carry());
}

TEST_CASE("HMCS40: a subtraction borrows through the carry", "[hmcs40]") {
  Pins pins;
  auto cpu = Program().at(kStart, {lxi(1), lyi(4), lmiiy(3), lyi(4), lai(5), kSec, kSmc}).chip(pins);
  steps(cpu, 7);
  CHECK(cpu.a() == 14);
  CHECK_FALSE(cpu.carry());
  CHECK_FALSE(cpu.status());
  CHECK(cpu.ram()[0x14] == 3);
}

TEST_CASE("HMCS40: a branch hangs on the status, which it sets again", "[hmcs40]") {
  Pins pins;
  // AI 1 of 3 doesn't carry: the first branch isn't taken, the second is
  auto cpu = Program().at(kStart, {lai(3), ai(1), kBr | 0x3F, kBr | 0x00}).chip(pins);
  steps(cpu, 3);
  CHECK(cpu.status());
  const auto third = cpu.next_address();
  CHECK((third & 0x3F) != 0x3F);
  steps(cpu, 1);
  CHECK(cpu.next_address() == 0x7C0);
}

TEST_CASE("HMCS40: LPU gives a branch and a call their page", "[hmcs40]") {
  Pins pins;
  auto cpu = Program().at(kStart, {kLpu | 2, kCal | 0x3F, lai(9)}).at(2, {lai(4), kRtn}).chip(pins);
  steps(cpu, 3);
  CHECK(cpu.a() == 4);
  CHECK((cpu.fetched_at() & 0x7C0) == 0x080);
  steps(cpu, 2);
  CHECK(cpu.a() == 9);
  CHECK((cpu.fetched_at() & 0x7C0) == 0x7C0);
}

TEST_CASE("HMCS40: ports read as high from either side, and D by its pin", "[hmcs40]") {
  Pins pins;
  pins.outside[0] = 0x2;
  pins.d_outside = 0x8000;
  auto cpu = Program()
                 .at(kStart, {lai(4), 0x2C0, 0x0C0, 0x2C3,                         // LRA 0, LAR 0, LRA 3
                              lyi(15), 0x094, lyi(6), 0x094, 0x090, 0x094, 0x290}) // TD, TD, SED, TD, RED
                 .chip(pins);
  steps(cpu, 4);
  CHECK(cpu.a() == 6);
  CHECK(pins.r[0] == 4);
  CHECK(pins.r[3] == 6);
  steps(cpu, 2);
  CHECK(cpu.status());
  steps(cpu, 2);
  CHECK_FALSE(cpu.status());
  steps(cpu, 2);
  CHECK(cpu.status());
  CHECK(pins.d == 0x0040);
  steps(cpu, 1);
  CHECK(pins.d == 0);
}

TEST_CASE("HMCS40: P fetches a word of the patterns", "[hmcs40]") {
  Pins pins;
  // from page 29: A, B and the operand 7 lead to $F55, which the file has at $815
  auto cpu =
      Program().at(kStart, {kLpu | 29, kBr | 0x3F}).at(29, {lai(5), lbi(1), kRec, 0x36F}).word(0x815, 0x3A7).chip(pins);
  steps(cpu, 5);
  const int before = pins.ticks;
  steps(cpu, 1);
  CHECK(pins.ticks == before + 2);
  CHECK(cpu.a() == 0xE);
  CHECK(cpu.b() == 0xA);
  CHECK(pins.r[2] == 0x5);
  CHECK(pins.r[3] == 0xE);
}

TEST_CASE("HMCS40: the timer and the pins interrupt", "[hmcs40]") {
  Pins pins;
  auto cpu = Program()
                 .at(kStart, {0x170 | 0xF, kRetf, kReif0, kSeie}) // LTI 15; then NOPs
                 .at(0, {lai(1), kRtni})
                 .at(1, {lai(2), kRtni})
                 .chip(pins);
  steps(cpu, 4);
  CHECK(cpu.a() == 0);
  cpu.set_interrupt(0, true);
  steps(cpu, 1);
  CHECK(cpu.a() == 2);
  steps(cpu, 1);
  CHECK((cpu.next_address() & 0x7C0) == 0x7C0);
  int waited = 0;
  while (cpu.a() != 1 && waited < 200) {
    cpu.step();
    ++waited;
  }
  CHECK(waited > 40);
  CHECK(waited < 64);
}

TEST_CASE("HMCS40: the smaller chip's memory comes again", "[hmcs40]") {
  Pins pins;
  // the HMCS43 has the files 0 to 3 whole, and one file above them
  auto cpu = Program(Model::Hmcs43).at(15, {lxi(6), lyi(2), lmiiy(7), lxi(3), lmiiy(8)}).chip(pins);
  steps(cpu, 5);
  CHECK(cpu.ram()[0x42] == 7);
  CHECK(cpu.ram()[0x33] == 8);
  CHECK(cpu.ram().size() == 0x80);
}

TEST_CASE("HMCS40: the disassembler has Hitachi's mnemonics", "[hmcs40]") {
  CHECK(disassemble_hmcs40(0x000) == "NOP");
  CHECK(disassemble_hmcs40(0x003) == "XSPXY");
  CHECK(disassemble_hmcs40(0x078) == "LAI $1");
  CHECK(disassemble_hmcs40(0x35F) == "LPU $1F");
  CHECK(disassemble_hmcs40(0x1C5) == "BR $05");
  CHECK(disassemble_hmcs40(0x206) == "REM 2");
  CHECK(disassemble_hmcs40(0x3FF) == "CAL $3F");
  CHECK(disassemble_hmcs40(0x3B0) == "?");
}
