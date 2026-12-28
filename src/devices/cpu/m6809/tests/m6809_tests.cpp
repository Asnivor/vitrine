// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The 6809 (devices/cpu/m6809): Martin Åkesson's MC6809 integration suite (mc6809-core, Apache-2.0; its source
// and binary in mc6809-core/), the data sheet's cycle counts instruction by instruction, the undocumented
// opcodes the Dragon's software uses, and the disassembler.

#include "devices/cpu/m6809/m6809.h"
#include "devices/cpu/m6809/m6809_disassembler.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <string>
#include <vector>

namespace {

using namespace vitrine::devices;

struct Bus;
using Cpu = M6809<Bus>;

// 64K of RAM with mc6809-core's harness registers: &FF00 pass, &FF01 fail (the test's number), &FF02 IRQ,
// &FF03 FIRQ, &FF04 an NMI.
struct Bus {
  std::array<std::uint8_t, 65536> mem{};
  Cpu* cpu = nullptr;
  std::uint64_t cycles = 0;
  int pass = -1, fail = -1;
  bool harness = false;
  std::uint8_t read(std::uint16_t a) {
    ++cycles;
    return mem[a];
  }
  void write(std::uint16_t a, std::uint8_t v) {
    ++cycles;
    if (harness) {
      switch (a) {
      case 0xFF00: pass = v; return;
      case 0xFF01: fail = v; return;
      case 0xFF02: cpu->irq = v != 0; return;
      case 0xFF03: cpu->firq = v != 0; return;
      case 0xFF04: cpu->nmi = true; return;
      default: break;
      }
    }
    mem[a] = v;
  }
  void instruction_start(std::uint16_t) {}
  void interrupt_taken(std::uint16_t) {}
};

std::filesystem::path suite_dir() {
  return std::filesystem::path(VITRINE_SOURCE_DIR) / "src" / "devices" / "cpu" / "m6809" / "tests" / "mc6809-core";
}

// A CPU at &1000 with `code` there, after its reset.
struct Rig {
  Bus bus;
  Cpu cpu{bus};
  explicit Rig(std::initializer_list<std::uint8_t> code) {
    bus.cpu = &cpu;
    std::uint16_t a = 0x1000;
    for (auto b : code) bus.mem[a++] = b;
    bus.mem[0xFFFE] = 0x10;
    bus.mem[0xFFFF] = 0x00;
    cpu.step();  // the reset sequence
    REQUIRE(cpu.PC == 0x1000);
    cpu.S = 0x0800;
    cpu.U = 0x0900;
    cpu.X = 0x2000;
    cpu.Y = 0x3000;
  }
  // the bus cycles the next instruction takes
  std::uint64_t run_one() {
    const auto before = bus.cycles;
    cpu.step();  // to LabelB...
    while (cpu.state() == Cpu::State::NextInstruction) {
      cpu.step();  // (again after a page prefix)
    }
    return bus.cycles - before;
  }
};

} // namespace

TEST_CASE("M6809: Martin Akesson's MC6809 integration suite passes", "[m6809]") {
  std::ifstream f(suite_dir() / "mc6809_test.bin", std::ios::binary);
  REQUIRE(f.good());
  const std::vector<std::uint8_t> bin{std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
  REQUIRE(bin.size() > 1000);
  Bus bus;
  Cpu cpu(bus);
  bus.cpu = &cpu;
  bus.harness = true;
  std::copy(bin.begin(), bin.end(), bus.mem.begin());
  while (bus.pass < 0 && bus.fail < 0 && bus.cycles < 10'000'000) {
    cpu.step();
  }
  INFO("failed test " << bus.fail << " at PC " << cpu.PC);
  CHECK(bus.fail < 0);
  CHECK(bus.pass >= 0);
}

TEST_CASE("M6809: cycle counts follow the data sheet", "[m6809]") {
  struct Case {
    const char* what;
    std::initializer_list<std::uint8_t> code;
    int cycles;
  };
  const Case cases[] = {
      {"NOP", {0x12}, 2},
      {"LDA #", {0x86, 0x01}, 2},
      {"LDA <", {0x96, 0x10}, 4},
      {"LDA >", {0xB6, 0x12, 0x34}, 5},
      {"LDA ,X", {0xA6, 0x84}, 4},
      {"LDA 5,X", {0xA6, 0x05}, 5},
      {"LDA ,X+", {0xA6, 0x80}, 6},
      {"LDA ,X++", {0xA6, 0x81}, 7},
      {"LDA ,-X", {0xA6, 0x82}, 6},
      {"LDA B,X", {0xA6, 0x85}, 5},
      {"LDA 8-bit,X", {0xA6, 0x88, 0x40}, 5},
      {"LDA 16-bit,X", {0xA6, 0x89, 0x01, 0x00}, 8},
      {"LDA D,X", {0xA6, 0x8B}, 8},
      {"LDA [,X]", {0xA6, 0x94}, 7},
      {"LDA [16-bit]", {0xA6, 0x9F, 0x20, 0x00}, 9},
      {"LDD #", {0xCC, 0x12, 0x34}, 3},
      {"LDX >", {0xBE, 0x20, 0x00}, 6},
      {"LDY #", {0x10, 0x8E, 0x12, 0x34}, 4},
      {"LDS <", {0x10, 0xDE, 0x20}, 6},
      {"STA >", {0xB7, 0x20, 0x00}, 5},
      {"STD ,X", {0xED, 0x84}, 5},
      {"ADDD #", {0xC3, 0x00, 0x01}, 4},
      {"CMPX #", {0x8C, 0x00, 0x01}, 4},
      {"CMPD #", {0x10, 0x83, 0x00, 0x01}, 5},
      {"CMPU >", {0x11, 0xB3, 0x20, 0x00}, 8},
      {"INC <", {0x0C, 0x10}, 6},
      {"TST >", {0x7D, 0x20, 0x00}, 7},
      {"CLRA", {0x4F}, 2},
      {"JMP >", {0x7E, 0x10, 0x00}, 4},
      {"JSR >", {0xBD, 0x10, 0x00}, 8},
      {"JSR ,X", {0xAD, 0x84}, 7},
      {"BSR", {0x8D, 0x00}, 7},
      {"LBSR", {0x17, 0x00, 0x00}, 9},
      {"BRA", {0x20, 0x00}, 3},
      {"LBRA", {0x16, 0x00, 0x00}, 5},
      {"LBNE taken", {0x10, 0x26, 0x00, 0x00}, 6},
      {"LBEQ not taken", {0x10, 0x27, 0x00, 0x00}, 5},
      {"PSHS A,B", {0x34, 0x06}, 7},
      {"PSHS all", {0x34, 0xFF}, 17},
      {"PULS A,B", {0x35, 0x06}, 7},
      {"TFR X,Y", {0x1F, 0x12}, 6},
      {"EXG X,Y", {0x1E, 0x12}, 8},
      {"ABX", {0x3A}, 3},
      {"SEX", {0x1D}, 2},
      {"MUL", {0x3D}, 11},
      {"DAA", {0x19}, 2},
      {"ORCC", {0x1A, 0x00}, 3},
      {"LEAX 5,X", {0x30, 0x05}, 5},
      {"LEAX ,X++", {0x30, 0x81}, 7},
      {"SWI", {0x3F}, 19},
      {"SWI2", {0x10, 0x3F}, 20},
  };
  for (const auto& c : cases) {
    Rig rig(c.code);
    rig.bus.mem[0xFFFA] = 0x10;  // SWI vectors back to the code
    rig.bus.mem[0xFFF4] = 0x10;
    INFO(c.what);
    CHECK(rig.run_one() == static_cast<std::uint64_t>(c.cycles));
  }
}

TEST_CASE("M6809: RTS and RTI take their documented cycles", "[m6809]") {
  Rig rts({0x39});
  rts.bus.mem[0x0800] = 0x10;
  rts.bus.mem[0x0801] = 0x00;
  CHECK(rts.run_one() == 5);
  Rig rti_firq({0x3B});  // E clear: CC and PC only
  rti_firq.bus.mem[0x0800] = 0x00;
  CHECK(rti_firq.run_one() == 6);
  Rig rti_full({0x3B});  // E set: everything
  rti_full.bus.mem[0x0800] = 0x80;
  CHECK(rti_full.run_one() == 15);
}

TEST_CASE("M6809: interrupts stack and vector as the data sheet says", "[m6809]") {
  Rig rig({0x1C, 0xAF, 0x12, 0x12, 0x12});  // ANDCC #$AF (I and F clear), NOPs
  rig.bus.mem[0xFFF8] = 0x20;  // IRQ handler at &2000
  rig.bus.mem[0xFFF9] = 0x00;
  rig.bus.mem[0xFFF6] = 0x30;  // FIRQ at &3000
  rig.bus.mem[0xFFF7] = 0x00;
  rig.run_one();
  rig.cpu.irq = true;
  rig.run_one();  // a NOP during which IRQ is seen
  rig.cpu.step();  // the interrupt's entry: 12 registers stacked
  rig.cpu.step();  // the vector
  CHECK(rig.cpu.PC == 0x2000);
  CHECK(rig.cpu.S == 0x0800 - 12);
  CHECK((rig.cpu.CC & Cpu::CC_I) != 0);
  CHECK((rig.cpu.CC & Cpu::CC_E) != 0);

  Rig fr({0x1C, 0xAF, 0x12, 0x12});
  fr.bus.mem[0xFFF6] = 0x30;
  fr.bus.mem[0xFFF7] = 0x00;
  fr.run_one();
  fr.cpu.firq = true;
  fr.run_one();
  fr.cpu.step();
  fr.cpu.step();
  CHECK(fr.cpu.PC == 0x3000);
  CHECK(fr.cpu.S == 0x0800 - 3);  // PC and CC only
  CHECK((fr.cpu.CC & (Cpu::CC_F | Cpu::CC_I)) == (Cpu::CC_F | Cpu::CC_I));
  CHECK((fr.cpu.CC & Cpu::CC_E) == 0);
}

TEST_CASE("M6809: SYNC waits for an interrupt line, even a masked one", "[m6809]") {
  Rig rig({0x1A, 0x50, 0x13, 0x86, 0x42});  // ORCC #$50 (masked), SYNC, LDA #$42
  rig.run_one();
  rig.run_one();  // SYNC
  for (int i = 0; i < 20; ++i) rig.cpu.step();
  CHECK(rig.cpu.PC == 0x1003);
  rig.cpu.firq = true;
  int steps = 0;
  while (rig.cpu.state() == Cpu::State::Sync && steps < 5) {
    rig.cpu.step();  // the line is latched on one cycle and acted on at the next
    ++steps;
  }
  CHECK(steps == 2);
  rig.cpu.firq = false;
  rig.run_one();  // carries on (masked: not taken)
  CHECK(rig.cpu.A == 0x42);
}

TEST_CASE("M6809: the undocumented opcodes do what the chip does", "[m6809]") {
  {
    Rig rig({0x10, 0x86, 0x77});  // &10 &86: page 2 falls through to LDA #
    rig.run_one();
    CHECK(rig.cpu.A == 0x77);
  }
  {
    Rig rig({0x86, 0x00, 0x4B});  // LDA #0; XDECA: DEC that sets carry on 0
    rig.run_one();
    rig.run_one();
    CHECK(rig.cpu.A == 0xFF);
    CHECK((rig.cpu.CC & Cpu::CC_C) != 0);
  }
  {
    Rig rig({0x1A, 0x01, 0x4E});  // ORCC #1; XCLRA: clears A, C kept
    rig.run_one();
    rig.run_one();
    CHECK(rig.cpu.A == 0);
    CHECK((rig.cpu.CC & Cpu::CC_C) != 0);
  }
  {
    Rig rig({0x1C, 0xFE, 0x86, 0x05, 0x42});  // ANDCC #$FE; LDA #5; NGCA with C clear: NEG
    rig.run_one();
    rig.run_one();
    rig.run_one();
    CHECK(rig.cpu.A == 0xFB);
  }
  {
    Rig rig({0x1A, 0x01, 0x86, 0x05, 0x42});  // C set: COM
    rig.run_one();
    rig.run_one();
    rig.run_one();
    CHECK(rig.cpu.A == 0xFA);
  }
  {
    Rig rig({0x1C, 0xFF, 0x38, 0xFE});  // ANDCC (illegal &38) takes a cycle more than &1C
    CHECK(rig.run_one() == 3);
    CHECK(rig.run_one() == 4);
  }
  {
    Rig rig({0x8E, 0x12, 0x34, 0x8F, 0x00, 0x00});  // LDX #$1234; STX # (illegal): stores X's low byte
    rig.run_one();
    rig.run_one();
    CHECK(rig.bus.mem[0x1005] == 0x34);
    CHECK(rig.cpu.PC == 0x1006);
    CHECK((rig.cpu.CC & Cpu::CC_N) != 0);
  }
  {
    Rig rig({0x14});  // HCF: locked up
    rig.run_one();
    for (int i = 0; i < 10; ++i) rig.cpu.step();
    CHECK(rig.cpu.PC == 0x1001);
  }
}

TEST_CASE("M6809: the disassembler", "[m6809]") {
  Bus bus;
  auto peek = [&](std::uint16_t a) { return bus.mem[a]; };
  const auto dis = [&](std::initializer_list<std::uint8_t> code) {
    std::uint16_t a = 0x4000;
    for (auto b : code) bus.mem[a++] = b;
    return disassemble_m6809(0x4000, peek);
  };
  auto d = dis({0x86, 0x12});
  CHECK(d.text == "LDA #$12");
  CHECK(d.length == 2);
  CHECK(dis({0xB7, 0xFF, 0x22}).text == "STA $FF22");
  CHECK(dis({0x10, 0x8E, 0x12, 0x34}).text == "LDY #$1234");
  CHECK(dis({0x10, 0x8E, 0x12, 0x34}).length == 4);
  CHECK(dis({0x34, 0x36}).text == "PSHS A,B,X,Y");
  CHECK(dis({0x36, 0x40}).text == "PSHU S");
  CHECK(dis({0x1F, 0x89}).text == "TFR A,B");
  CHECK(dis({0xA6, 0x9F, 0xC0, 0x00}).text == "LDA [$C000]");
  CHECK(dis({0xA6, 0xA1}).text == "LDA ,Y++");
  CHECK(dis({0xE6, 0x1F}).text == "LDB -1,X");
  CHECK(dis({0x20, 0xFE}).text == "BRA $4000");
  CHECK(dis({0x10, 0x27, 0x00, 0x10}).text == "LBEQ $4014");
  CHECK(dis({0x96, 0x10}).text == "LDA <$10");
  CHECK(dis({0x4B}).text == "XDECA*");
  CHECK(dis({0x11, 0x3F}).text == "SWI3");
}

TEST_CASE("M6809: power-on and reset produce the documented initial state", "[m6809]") {
  Bus bus;
  Cpu cpu(bus);
  bus.cpu = &cpu;
  cpu.A = 0x12;
  cpu.B = 0x34;
  cpu.X = 0x5678;
  cpu.Y = 0x9ABC;
  cpu.U = 0xDEF0;
  cpu.S = 0x1234;
  cpu.DP = 0xAA;
  cpu.CC = 0xFF;
  cpu.power_on();

  CHECK(cpu.A == 0);
  CHECK(cpu.B == 0);
  CHECK(cpu.X == 0);
  CHECK(cpu.Y == 0);
  CHECK(cpu.U == 0);
  CHECK(cpu.S == 0);
  CHECK(cpu.PC == 0);
  CHECK(cpu.DP == 0);
  CHECK(cpu.CC == 0);

  bus.mem[0xFFFE] = 0x40;
  bus.mem[0xFFFF] = 0x00;
  cpu.step();
  CHECK(cpu.DP == 0);
  CHECK((cpu.CC & (Cpu::CC_F | Cpu::CC_I)) == (Cpu::CC_F | Cpu::CC_I));
  cpu.step();
  CHECK(cpu.PC == 0x4000);
}

TEST_CASE("M6809: 16-bit and 8-bit post-increment addressing wraps X", "[m6809]") {
  Rig rig({0xA6, 0x80, 0xA6, 0x81});
  rig.cpu.X = 0xFFFF;
  rig.bus.mem[0xFFFF] = 0x5A;
  rig.run_one();
  CHECK(rig.cpu.A == 0x5A);
  CHECK(rig.cpu.X == 0); // ,X+ increments 16-bit X from FFFF to 0000

  rig.bus.mem[0x0000] = 0xA5;
  rig.run_one();
  CHECK(rig.cpu.A == 0xA5);
  CHECK(rig.cpu.X == 0x0002); // ,X++ adds 2 after the read
}

TEST_CASE("M6809: PSHS and PULS preserve the full machine stack", "[m6809]") {
  Rig rig({0x34, 0xFF, 0x35, 0xFF});
  rig.cpu.CC = Cpu::CC_C;
  rig.cpu.A = 0x12;
  rig.cpu.B = 0x34;
  rig.cpu.DP = 0x56;
  rig.cpu.X = 0x789A;
  rig.cpu.Y = 0xBCDE;
  rig.cpu.U = 0xF012;
  rig.cpu.S = 0x0002;

  rig.run_one();
  CHECK(rig.cpu.S == 0xFFF6); // 12 pushed bytes leave 0002 - 12 = FFF6
  rig.cpu.A = 0;
  rig.cpu.B = 0;
  rig.cpu.X = 0;
  rig.cpu.Y = 0;
  rig.cpu.U = 0;
  rig.run_one();
  CHECK(rig.cpu.A == 0x12);
  CHECK(rig.cpu.B == 0x34);
  CHECK(rig.cpu.DP == 0x56);
  CHECK(rig.cpu.X == 0x789A);
  CHECK(rig.cpu.Y == 0xBCDE);
  CHECK(rig.cpu.U == 0xF012);
  CHECK(rig.cpu.PC == 0x1002);
  CHECK(rig.cpu.S == 0x0002);
}

TEST_CASE("M6809: RTI restores full and partial interrupt frames", "[m6809]") {
  {
    Rig rig({0x3B});
    rig.cpu.S = 0x0800;
    rig.bus.mem[0x0800] = 0x00;
    rig.bus.mem[0x0801] = 0x20;
    rig.bus.mem[0x0802] = 0x00;
    rig.run_one();
    CHECK(rig.cpu.PC == 0x2000);
    CHECK(rig.cpu.S == 0x0803);
  }
  {
    Rig rig({0x3B});
    rig.cpu.S = 0x0800;
    rig.bus.mem[0x0800] = 0x80;
    rig.bus.mem[0x0801] = 0x12;
    rig.bus.mem[0x0802] = 0x34;
    rig.bus.mem[0x0803] = 0x56;
    rig.bus.mem[0x0804] = 0x78;
    rig.bus.mem[0x0805] = 0x9A;
    rig.bus.mem[0x0806] = 0xBC;
    rig.bus.mem[0x0807] = 0xDE;
    rig.bus.mem[0x0808] = 0xF0;
    rig.bus.mem[0x0809] = 0x12;
    rig.bus.mem[0x080A] = 0x34;
    rig.bus.mem[0x080B] = 0x12;
    rig.run_one();
    CHECK(rig.cpu.PC == 0x3412);
  }
}
