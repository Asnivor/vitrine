// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Mitsubishi's M58846.

#include "devices/cpu/melps4/melps4.h"
#include "devices/cpu/melps4/melps4_disassembler.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <stdexcept>
#include <vector>

namespace {

using namespace vitrine::devices;

struct Pins {
  std::array<std::uint8_t, 7> outside{};
  std::array<std::uint8_t, 7> ports{};
  std::uint16_t d_outside = 0;
  std::uint16_t d = 0;
  int ticks = 0;

  void instruction_start(std::uint16_t /*address*/) {}
  [[nodiscard]] std::uint8_t read_port(int port) const { return outside[static_cast<std::size_t>(port)]; }
  [[nodiscard]] std::uint16_t read_d() const { return d_outside; }
  void write_port(int port, std::uint8_t lines) { ports[static_cast<std::size_t>(port)] = lines; }
  void write_d(std::uint16_t lines) { d = lines; }
  void tick() { ++ticks; }
};
using Cpu = Melps4<Pins>;

struct Part {
  std::size_t address;
  std::vector<int> code;
};

[[nodiscard]] Cpu chip(Pins& pins, std::initializer_list<Part> parts) {
  std::vector<std::uint8_t> rom(Cpu::kRomBytes);
  for (const Part& part : parts) {
    std::size_t at = part.address * 2;
    for (const int word : part.code) {
      rom[at++] = static_cast<std::uint8_t>(word & 0xFF);
      rom[at++] = static_cast<std::uint8_t>(word >> 8);
    }
  }
  Cpu cpu(pins, rom);
  cpu.power_on();
  return cpu;
}

void steps(Cpu& cpu, int count) {
  for (int step = 0; step < count; ++step) {
    cpu.step();
  }
}

} // namespace

TEST_CASE("MELPS 4: a program has the size that its chip has", "[melps4]") {
  Pins pins;
  CHECK_THROWS_AS(Cpu(pins, std::vector<std::uint8_t>(0x800)), std::runtime_error);
}

TEST_CASE("MELPS 4: sums skip by their carry", "[melps4]") {
  Pins pins;
  // LA 9; LA 1; A 7; NOP; LA 12; A 6; TBA; SC; LXY 1,3; LXY 0,0; AMC
  Cpu cpu = chip(pins, {{0, {0x0B9, 0x0B1, 0x0A7, 0x000, 0x0BC, 0x0A6, 0x01C, 0x049, 0x0D3, 0x0C0, 0x043}}});
  steps(cpu, 3);
  CHECK(cpu.a() == 0); // the second LA doesn't count, and 9 + 7 has a carry
  steps(cpu, 4);
  CHECK(cpu.b() == 2);
  steps(cpu, 3);
  CHECK(cpu.data_pointer() == 0x13); // nor does the second LXY
  cpu.ram()[0x13] = 13;
  steps(cpu, 1);
  CHECK(cpu.a() == 0); // 2, 13 and the carry
  CHECK(cpu.carry());

  Cpu other = chip(pins, {{0, {0x0B3, 0x0A2, 0x0BF, 0x000, 0x0B4}}}); // LA 3; A 2 has none, so it skips
  steps(other, 5);
  CHECK(other.a() == 4);
}

TEST_CASE("MELPS 4: the memory and its two pointers", "[melps4]") {
  Pins pins;
  // LXY 2,15; LA 5; XAMI 1; (skipped) LA 1; LCPS 1; LXY 0,4; LZ 1; SB 2; LCPS 0
  Cpu cpu = chip(pins, {{0, {0x0EF, 0x0B5, 0x06D, 0x0B1, 0x041, 0x0C4, 0x04B, 0x04E, 0x040, 0x069}}});
  steps(cpu, 4);
  CHECK(cpu.ram()[0x2F] == 5);
  CHECK(cpu.a() == 0);
  CHECK(cpu.data_pointer() == 0x30);
  steps(cpu, 5);
  CHECK(cpu.ram()[0x44] == 4);
  CHECK(cpu.data_pointer() == 0x30);
  steps(cpu, 1); // XAMD 1
  CHECK(cpu.data_pointer() == 0x2F);
}

TEST_CASE("MELPS 4: jumps, pages and subroutines", "[melps4]") {
  Pins pins;
  Cpu cpu = chip(pins, {{0x000, {0x105, 0x075, 0x190}}, // BM 05; SP 5; B 10
                        {0x105, {0x112, 0x187}},        // BM 12, which keeps no place in a subroutine; and B 07
                        {0x112, {0x187}},               // B 07 goes to the page 3 from here
                        {0x187, {0x044}},               // RT
                        {0x290, {0x0B6, 0x001, 0x1A0}}, // LA 6; BA; B 20
                        {0x2A6, {0x1FF}},
                        {0x2FF, {0x000}}});
  steps(cpu, 1);
  CHECK(cpu.next_address() == 0x105);
  steps(cpu, 2);
  CHECK(cpu.next_address() == 0x187);
  steps(cpu, 1);
  CHECK(cpu.next_address() == 1);
  steps(cpu, 2);
  CHECK(cpu.next_address() == 0x290);
  steps(cpu, 3);
  CHECK(cpu.next_address() == 0x2A6);
  steps(cpu, 2);
  CHECK(cpu.next_address() == 0x280); // a page's end runs into its beginning
}

TEST_CASE("MELPS 4: a skipped page takes its jump with it", "[melps4]") {
  Pins pins;
  Cpu cpu = chip(pins, {{0, {0x0C0, 0x030, 0x075, 0x190, 0x0B7}}}); // LXY 0,0; SEY 0; SP 5; B 10; LA 7
  steps(cpu, 5);
  CHECK(cpu.a() == 7);
  CHECK(pins.ticks == 5);
}

TEST_CASE("MELPS 4: the pins", "[melps4]") {
  Pins pins;
  // LXY 0,11; SD; LA 3; TBA; A 6; OSAB; OFA; OGA; SU; IAK; SZK 1; LA 4; SZD; RD
  Cpu cpu = chip(
      pins, {{0, {0x0CB, 0x015, 0x0B3, 0x01C, 0x0A6, 0x01B, 0x081, 0x084, 0x007, 0x057, 0x059, 0x0B4, 0x02B, 0x014}}});
  pins.outside[Cpu::kK] = 0x9;
  steps(cpu, 9);
  CHECK(pins.d == 0x800);
  CHECK(pins.ports[Cpu::kSLow] == 9);
  CHECK(pins.ports[Cpu::kSHigh] == 3);
  CHECK(pins.ports[Cpu::kF] == 9);
  CHECK(pins.ports[Cpu::kG] == 9);
  CHECK(pins.ports[Cpu::kU] == 1);
  steps(cpu, 3);
  CHECK(cpu.a() == 9);
  steps(cpu, 2);
  CHECK(pins.d == 0);
}

TEST_CASE("MELPS 4: the timers", "[melps4]") {
  Pins pins;
  // LA 15; TBA; LA 12; T2AB; LA 9; TVA; EI; B 07
  Cpu cpu = chip(pins, {{0, {0x0BF, 0x01C, 0x0BC, 0x085, 0x0B9, 0x086, 0x005, 0x187}}});
  steps(cpu, 9);
  CHECK(pins.ports[Cpu::kT] == 1); // four cycles of it since TVA
  steps(cpu, 4);
  CHECK(pins.ports[Cpu::kT] == 0);
  while (pins.ticks < 127) {
    cpu.step();
  }
  CHECK(cpu.next_address() == 7);
  cpu.step();
  CHECK(cpu.fetched_at() == 7); // none right after a jump, and this one jumps for ever
}

TEST_CASE("MELPS 4: the pin INT", "[melps4]") {
  Pins pins;
  Cpu cpu = chip(pins, {{0, {0x005, 0x000, 0x000, 0x000}}, {0x080, {0x0B8, 0x046}}});
  steps(cpu, 1);
  cpu.set_interrupt(true);
  steps(cpu, 1); // EI holds it off for one
  CHECK(cpu.next_address() == 2);
  steps(cpu, 1);
  CHECK(cpu.fetched_at() == 0x080);
  CHECK(pins.ticks == 4);
  steps(cpu, 1);
  CHECK(cpu.next_address() == 2);
  CHECK(cpu.a() == 8);
}

TEST_CASE("MELPS 4 is listed", "[melps4]") {
  CHECK(disassemble_melps4(0x290, 0x1A0) == "B 2A0");
  CHECK(disassemble_melps4(0, 0x105) == "BM 105");
  CHECK(disassemble_melps4(0, 0x0D3) == "LXY 1,3");
  CHECK(disassemble_melps4(0, 0x06D) == "XAMI 1");
  CHECK(disassemble_melps4(0, 0x041) == "LCPS 1");
  CHECK(disassemble_melps4(0, 0x085) == "T2AB");
  CHECK(disassemble_melps4(0, 0x03F) == "SEY 15");
}
