// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/cop400/cop400.h"
#include "devices/cpu/cop400/cop400_disassembler.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <initializer_list>
#include <vector>

namespace {

struct Pins {
  std::uint8_t g = 15;
  std::uint8_t l = 0;
  std::uint8_t in = 0;
  bool si = false;
  int d_out = -1;
  int g_out = -1;
};

struct TestLink {
  Pins* pins;
  std::uint8_t g_in() { return pins->g; }
  std::uint8_t l_in() { return pins->l; }
  std::uint8_t in_in() { return pins->in; }
  bool si() { return pins->si; }
  void d_out(std::uint8_t value) { pins->d_out = value; }
  void g_out(std::uint8_t value) { pins->g_out = value; }
};

struct Bench {
  explicit Bench(std::initializer_list<std::uint8_t> program,
                 vitrine::devices::Cop400Model model = vitrine::devices::Cop400Model::Cop420)
      : cpu(TestLink{&pins}, model) {
    std::ranges::copy(program, rom.begin());
    cpu.set_rom(rom);
    cpu.reset();
  }
  void run(int cycles) {
    for (int i = 0; i < cycles; ++i) {
      cpu.step();
    }
  }
  Pins pins;
  std::vector<std::uint8_t> rom = std::vector<std::uint8_t>(2048, 0x44);
  vitrine::devices::Cop420<TestLink> cpu;
};

} // namespace

TEST_CASE("COP420: AISC skips the next instruction on a carry", "[cop400]") {
  // CLRA; AISC 9; AISC 8 (carries); CLRA (skipped); AISC 3
  Bench bench{0x00, 0x59, 0x58, 0x00, 0x53};
  bench.run(5);
  CHECK(bench.cpu.a() == 4);
  CHECK(bench.cpu.pc() == 5);
}

TEST_CASE("COP420: a skip passes over both bytes of a long instruction", "[cop400]") {
  // SC; SKC; JMP 200; CLRA; AISC 7
  Bench bench{0x22, 0x20, 0x62, 0x00, 0x00, 0x57};
  bench.run(6);
  CHECK(bench.cpu.pc() == 6);
  CHECK(bench.cpu.a() == 7);
}

TEST_CASE("COP420: only the first LBI of a run counts", "[cop400]") {
  // LBI 0,9; LBI 3,12; LBI 2,2 (long); STII 5
  Bench bench{0x08, 0x3b, 0x33, 0xa2, 0x75};
  bench.run(5);
  CHECK(bench.cpu.ram()[0x09] == 5);
  CHECK(bench.cpu.b() == 0x0a);
}

TEST_CASE("COP420: XIS and XDS skip when the digit wraps", "[cop400]") {
  // LBI 0,15; CLRA; AISC 6; XIS 1; CLRA (skipped); AISC 1
  Bench bench{0x0e, 0x00, 0x56, 0x14, 0x00, 0x51};
  bench.run(6);
  CHECK(bench.cpu.ram()[0x0f] == 6);
  CHECK(bench.cpu.b() == 0x10);
  CHECK(bench.cpu.a() == 1);
}

TEST_CASE("COP420: subroutines, and JSRP into page 2", "[cop400]") {
  // JSR 100; AISC 1; JSRP 085; AISC 1
  Bench bench{0x69, 0x00, 0x51, 0x85, 0x51};
  bench.rom[0x100] = 0x52;
  bench.rom[0x101] = 0x48;
  bench.rom[0x085] = 0x54;
  bench.rom[0x086] = 0x48;
  bench.run(9);
  CHECK(bench.cpu.a() == 8);
  CHECK(bench.cpu.pc() == 5);
}

TEST_CASE("COP420: JID and LQID go by A and RAM", "[cop400]") {
  // LBI 0,0; STII 4; LBI 0,0; AISC 3; LQID; JID
  Bench bench{0x0f, 0x74, 0x0f, 0x53, 0xbf, 0xff};
  bench.rom[0x34] = 0x5a;
  bench.run(6);
  CHECK(bench.cpu.l_out() == 0x5a);
  CHECK(bench.cpu.pc() == 5);
  bench.run(2);
  CHECK(bench.cpu.pc() == 0x5a);
}

TEST_CASE("COP420: the timer carries every 1,024 cycles", "[cop400]") {
  // SKT; JP 3; (3) SKT; JP 3; AISC 1
  Bench bench{0x41, 0xc3, 0x44, 0x41, 0xc3, 0x51};
  bench.run(1000);
  CHECK(bench.cpu.a() == 0);
  bench.run(40);
  CHECK(bench.cpu.a() == 1);
}

TEST_CASE("COP420: the ports", "[cop400]") {
  // OGI 11; ING; LBI 0,9; OBD; INL; CAMQ; LEI 4
  Bench bench{0x33, 0x5b, 0x33, 0x2a, 0x08, 0x33, 0x3e, 0x33, 0x2e, 0x33, 0x3c, 0x33, 0x64};
  bench.pins.g = 0b1101;
  bench.pins.l = 0xc7;
  bench.run(4);
  CHECK(bench.pins.g_out == 11);
  CHECK(bench.cpu.a() == 0b1001);  // the latch and the pins
  bench.run(3);
  CHECK(bench.pins.d_out == 9);
  bench.run(4);
  CHECK(bench.cpu.a() == 7);
  CHECK(bench.cpu.l_out() == 0x7c);
  CHECK_FALSE(bench.cpu.l_enabled());
  bench.run(2);
  CHECK(bench.cpu.l_enabled());
}

TEST_CASE("COP420: SIO shifts, or counts falling edges", "[cop400]") {
  // LEI 1; CLRA; XAS; then NOPs
  Bench counter{0x33, 0x61, 0x00, 0x4f};
  counter.pins.si = true;
  counter.run(6);
  counter.pins.si = false;
  counter.run(3);
  counter.rom[9] = 0x4f;
  counter.run(1);
  CHECK(counter.cpu.a() == 15);

  // LEI 8; CLRA; AISC 8; XAS: the top bit comes out on SO
  Bench shifter{0x33, 0x68, 0x00, 0x58, 0x4f};
  shifter.run(5);
  CHECK(shifter.cpu.so());
  shifter.run(1);
  CHECK_FALSE(shifter.cpu.so());
}

TEST_CASE("COP420: XAS puts the carry on SK while SIO counts", "[cop400]") {
  // LEI 1; SC; XAS; RC; XAS
  Bench bench{0x33, 0x61, 0x22, 0x4f, 0x32, 0x4f};
  bench.run(4);
  CHECK(bench.cpu.sk());
  bench.run(2);
  CHECK_FALSE(bench.cpu.sk());
}

TEST_CASE("COP420: IN1 falling interrupts, and RET takes the next instruction up", "[cop400]") {
  // LEI 2; AISC 1 ... ; the handler at 0FF is a NOP, then RET
  Bench bench{0x33, 0x62, 0x51, 0x51, 0x51, 0x51, 0x51, 0x51};
  bench.rom[0x100] = 0x48;
  bench.pins.in = 2;
  bench.run(3);
  bench.pins.in = 0;
  bench.run(8);
  CHECK(bench.cpu.pc() == 8);
  CHECK(bench.cpu.a() == 6);
}

TEST_CASE("COP410: 32 nibbles and two levels of stack", "[cop400]") {
  using vitrine::devices::Cop400Model;
  // LBI 1,9; STII 5; CLRA; AISC 1; CAB; LD
  Bench bench{{0x18, 0x75, 0x00, 0x51, 0x50, 0x05}, Cop400Model::Cop410};
  bench.run(6);
  CHECK(bench.cpu.b() == 0x11);
  CHECK(bench.cpu.a() == 5); // digit 9 is digit 1

  // JMP can't reach past 512 bytes, so 62 is no jump and takes one byte
  Bench short_jump{{0x62, 0x00, 0x54}, Cop400Model::Cop410};
  short_jump.run(3);
  CHECK(short_jump.cpu.a() == 4);
}

TEST_CASE("COP444: 2 KB and 128 nibbles", "[cop400]") {
  using vitrine::devices::Cop400Model;
  // LBI 5,3 (long); STII 9; LDD 5,3; JMP 600
  Bench bench{{0x33, 0xd3, 0x79, 0x23, 0x53, 0x66, 0x00}, Cop400Model::Cop444};
  bench.run(3);
  CHECK(bench.cpu.ram()[0x53] == 9);
  bench.run(2);
  CHECK(bench.cpu.a() == 9);
  bench.run(2);
  CHECK(bench.cpu.pc() == 0x600);

  Bench registers{{0x57, 0x12}, Cop400Model::Cop444};
  registers.run(2);
  CHECK(registers.cpu.b() == 0x70);
}

TEST_CASE("COP420: a host's byte on the MICROBUS lands in Q and clears G0", "[cop400]") {
  Bench bench{0x33, 0x5f}; // OGI 15
  bench.run(2);
  CHECK(bench.cpu.g() == 15);
  bench.cpu.host_write(0x9c);
  CHECK(bench.cpu.l_out() == 0x9c);
  CHECK(bench.cpu.host_read() == 0x9c);
  CHECK(bench.cpu.g() == 14);
  CHECK(bench.pins.g_out == 14);
}

TEST_CASE("COP420 disassembly", "[cop400]") {
  const std::array<std::uint8_t, 12> rom = {0x69, 0x23, 0x33, 0x3C, 0x0E, 0xC5, 0x85, 0xFF, 0x23, 0x9A, 0x37, 0x5F};
  CHECK(vitrine::devices::disassemble_cop420(rom, 0).text == "JSR &123");
  CHECK(vitrine::devices::disassemble_cop420(rom, 2).text == "CAMQ");
  CHECK(vitrine::devices::disassemble_cop420(rom, 2).length == 2);
  CHECK(vitrine::devices::disassemble_cop420(rom, 4).text == "LBI 0,15");
  CHECK(vitrine::devices::disassemble_cop420(rom, 5).text == "JP &005");
  CHECK(vitrine::devices::disassemble_cop420(rom, 6).text == "JSRP &085");
  CHECK(vitrine::devices::disassemble_cop420(rom, 7).text == "JID");
  CHECK(vitrine::devices::disassemble_cop420(rom, 8).text == "XAD 1,10");
  CHECK(vitrine::devices::disassemble_cop420(rom, 10).text == "XDS 3");
  CHECK(vitrine::devices::disassemble_cop420(rom, 11).text == "AISC 15");
}
