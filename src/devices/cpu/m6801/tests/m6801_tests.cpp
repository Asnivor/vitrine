// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The MC6803 (devices/cpu/m6801): instruction timings against MAME's table, the flags of every ALU operation,
// addressing modes, branches and subroutines, interrupts, the timer, the ports and the disassembler.

#include "devices/cpu/m6801/m6801.h"
#include "devices/cpu/m6801/m6801_disassembler.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <iterator>
#include <vector>

namespace {

using namespace vitrine::devices;

struct Bus;
using Cpu = M6801<Bus>;

struct Bus {
  std::vector<std::uint8_t> mem = std::vector<std::uint8_t>(65536, 0);
  Cpu* cpu = nullptr;
  std::uint64_t cycles = 0;
  std::uint8_t port_in_values[4] = {0xFF, 0xFF, 0xFF, 0xFF};
  std::uint8_t port_out_value[4] = {};
  std::uint8_t port_out_ddr[4] = {};
  int port_outs = 0;
  int interrupts = 0;
  std::uint16_t last_vector = 0;

  Bus() {
    mem[0xFFFE] = 0x10;
    mem[0xFFFF] = 0x00;
    mem[0xFFFC] = 0x20;  // NMI
    mem[0xFFFD] = 0x00;
    mem[0xFFFA] = 0x30;  // SWI
    mem[0xFFFB] = 0x00;
    mem[0xFFF8] = 0x40;  // IRQ
    mem[0xFFF9] = 0x00;
    mem[0xFFF6] = 0x50;  // ICI
    mem[0xFFF7] = 0x00;
    mem[0xFFF4] = 0x60;  // OCI
    mem[0xFFF5] = 0x00;
    mem[0xFFF2] = 0x70;  // TOI
    mem[0xFFF3] = 0x00;
    mem[0xFFF0] = 0x80;  // SCI
    mem[0xFFF1] = 0x00;
  }
  std::uint8_t read(std::uint16_t a) { return mem[a]; }
  void write(std::uint16_t a, std::uint8_t v) { mem[a] = v; }
  void instruction_start(std::uint16_t) {}
  void interrupt_taken(std::uint16_t vector) {
    ++interrupts;
    last_vector = vector;
  }
  std::uint8_t port_in(int port) { return port_in_values[port & 3]; }
  void port_out(int port, std::uint8_t value, std::uint8_t ddr) {
    port_out_value[port & 3] = value;
    port_out_ddr[port & 3] = ddr;
    ++port_outs;
  }
  void io_write(std::uint16_t, std::uint8_t) {}
};

TEST_CASE("HD6301: its own instructions are disassembled", "[m6801]") {
  const std::vector<std::uint8_t> code = {0x72, 0x04, 0x03, 0x6B, 0x80, 0x05, 0x18, 0x1A, 0x86, 0x12};
  const auto peek = [&](std::uint16_t address) { return address < code.size() ? code[address] : std::uint8_t{0}; };
  CHECK(disassemble_hd6301(0, peek).text == "OIM #$04,$03");
  CHECK(disassemble_hd6301(0, peek).length == 3);
  CHECK(disassemble_hd6301(3, peek).text == "TIM #$80,$05,X");
  CHECK(disassemble_hd6301(6, peek).text == "XGDX");
  CHECK(disassemble_hd6301(7, peek).text == "SLP");
  CHECK(disassemble_hd6301(8, peek).text == "LDA #$12");
  CHECK(disassemble_m6801(0, peek).text == "ILLEGAL");
}

TEST_CASE("M6801: TAP and CLI let one more instruction pass before an interrupt", "[m6801]") {
  const auto run = [](std::initializer_list<std::uint8_t> program, int steps) {
    Bus bus;
    std::copy(program.begin(), program.end(), bus.mem.begin() + 0x1000);
    Cpu cpu(bus);
    cpu.power_on();
    cpu.S = 0x01FF;
    cpu.A = 0;
    cpu.set_irq(true);
    for (int count = 0; count < steps; ++count) {
      cpu.step();
    }
    return cpu.PC;
  };
  CHECK(run({0x0E, 0x01, 0x01}, 2) == 0x1002);       // CLI, NOP
  CHECK(run({0x0E, 0x01, 0x01}, 3) == 0x4000);       // the interrupt
  CHECK(run({0x06, 0x0F, 0x01, 0x01}, 4) == 0x1004); // TAP, SEI: never
  CHECK(run({0x0E, 0x0E, 0x01}, 3) == 0x4000);       // only the instruction that unmasks counts
}

struct ExternalPageBus : Bus {
  static constexpr bool kExternalPage = true;
};

TEST_CASE("M6801: a machine can answer the page below the internal RAM", "[m6801]") {
  // LDAA <40, STAA <7F, STAA <80
  constexpr std::uint8_t kProgram[] = {0x96, 0x40, 0x97, 0x7F, 0x97, 0x80};
  ExternalPageBus external;
  external.mem[0x40] = 0x5A;
  std::copy(std::begin(kProgram), std::end(kProgram), external.mem.begin() + 0x1000);
  M6801<ExternalPageBus, true> cpu(external);
  cpu.power_on();
  for (int count = 0; count < 3; ++count) {
    cpu.step();
  }
  CHECK(cpu.A == 0x5A);
  CHECK(external.mem[0x7F] == 0x5A);
  CHECK(external.mem[0x80] == 0); // the chip's own
  std::uint8_t value = 0;
  CHECK_FALSE(cpu.peek_internal(0x40, value));
  CHECK(cpu.peek_internal(0x80, value));
  CHECK(value == 0x5A);

  Bus internal;
  internal.mem[0x40] = 0x5A;
  std::copy(std::begin(kProgram), std::end(kProgram), internal.mem.begin() + 0x1000);
  M6801<Bus, true> other(internal);
  other.power_on();
  other.step();
  CHECK(other.A == 0xFF);
  CHECK(other.peek_internal(0x40, value));
}

// The HD6303X's six ports.
struct ExtendedBus {
  std::vector<std::uint8_t> mem = std::vector<std::uint8_t>(65536, 0x01); // NOPs
  std::array<std::uint8_t, 6> in{};
  std::array<std::uint8_t, 6> out{};
  std::uint16_t last_vector = 0;

  ExtendedBus() {
    for (std::size_t vector = 0xFFE0; vector < 0x10000; vector += 2) {
      mem[vector] = 0x10;
      mem[vector + 1] = 0x00;
    }
  }
  std::uint8_t read(std::uint16_t address) { return mem[address]; }
  void write(std::uint16_t address, std::uint8_t value) { mem[address] = value; }
  void instruction_start(std::uint16_t /*pc*/) {}
  void interrupt_taken(std::uint16_t vector) { last_vector = vector; }
  std::uint8_t port_in(int port) { return in[static_cast<std::size_t>(port)]; }
  void port_out(int port, std::uint8_t value, std::uint8_t /*direction*/) {
    out[static_cast<std::size_t>(port)] = value;
  }
  void io_write(std::uint16_t /*address*/, std::uint8_t /*value*/) {}
};

void run_hd6303x(ExtendedBus& bus, Hd6303x<ExtendedBus>& cpu, std::initializer_list<std::uint8_t> program) {
  std::copy(program.begin(), program.end(), bus.mem.begin() + 0x1000);
  cpu.power_on();
  const auto end = static_cast<std::uint16_t>(0x1000 + program.size());
  for (int count = 0; count < 100 && cpu.PC != end; ++count) {
    cpu.step();
  }
  CHECK(cpu.PC == end);
}

TEST_CASE("HD6303X: its memory and ports", "[m6801][psion2]") {
  ExtendedBus bus;
  Hd6303x<ExtendedBus> cpu(bus);
  bus.in[4] = 0x5A;
  // LDAA #A5; STAA <40; LDAA #02; STAA <01; LDAA #C1; STAA <03; LDAA #0F; STAA <16; LDAA #36; STAA <17; LDAB <15
  run_hd6303x(bus, cpu, {0x86, 0xA5, 0x97, 0x40, 0x86, 0x02, 0x97, 0x01, 0x86, 0xC1, 0x97, 0x03,
                         0x86, 0x0F, 0x97, 0x16, 0x86, 0x36, 0x97, 0x17, 0xD6, 0x15});
  std::uint8_t value = 0;
  CHECK(cpu.peek_internal(0x40, value));
  CHECK(value == 0xA5);
  CHECK(bus.mem[0x40] == 0x01);
  CHECK(bus.out[1] == 0xC1);
  CHECK(bus.out[5] == 0xF6);
  CHECK(cpu.B == 0x5A);
}

TEST_CASE("HD6303X: the 8-bit timer interrupts at its constant", "[m6801][psion2]") {
  ExtendedBus bus;
  Hd6303x<ExtendedBus> cpu(bus);
  // LDS #2000; LDAA #09; STAA <1C; LDAA #50 (E, interrupt); STAA <1B; CLI
  run_hd6303x(bus, cpu, {0x8E, 0x20, 0x00, 0x86, 0x09, 0x97, 0x1C, 0x86, 0x50, 0x97, 0x1B, 0x0E});
  for (int count = 0; count < 12 && bus.last_vector != 0xFFEC; ++count) {
    cpu.step();
  }
  CHECK(bus.last_vector == 0xFFEC);
}

TEST_CASE("HD6303X: an interrupt pin needs its enable, and wakes it from sleep", "[m6801][psion2]") {
  ExtendedBus bus;
  Hd6303x<ExtendedBus> cpu(bus);
  // LDS #2000; CLI; SLP
  run_hd6303x(bus, cpu, {0x8E, 0x20, 0x00, 0x0E, 0x1A});
  cpu.set_irq2(true);
  cpu.step();
  CHECK(cpu.PC == 0x1005);
  // LDS #2000; LDAA #42; STAA <14; CLI
  run_hd6303x(bus, cpu, {0x8E, 0x20, 0x00, 0x86, 0x42, 0x97, 0x14, 0x0E});
  cpu.set_irq2(true);
  cpu.step(); // CLI lets one more instruction pass
  cpu.step();
  CHECK(bus.last_vector == 0xFFEA);
}

TEST_CASE("MC6801U4: its memory and its second and third compare", "[m6801][ctvboy]") {
  Bus bus;
  // LDAA #55 : STAA <40 : LDD #0040 : STD <1A : LDD #0060 : STD <1C : LDAA #30 : STAA <18 : CLI : BRA *
  constexpr std::array<std::uint8_t, 21> kProgram = {0x86, 0x55, 0x97, 0x40, 0xCC, 0x00, 0x40, 0xDD, 0x1A, 0xCC, 0x00,
                                                     0x60, 0xDD, 0x1C, 0x86, 0x30, 0x97, 0x18, 0x0E, 0x20, 0xFE};
  std::copy(kProgram.begin(), kProgram.end(), bus.mem.begin() + 0x1000);
  // the interrupt: LDAB <19 : LDAA #FF : STAA <1A : LDAA <19 : RTI
  constexpr std::array<std::uint8_t, 9> kInterrupt = {0xD6, 0x19, 0x86, 0xFF, 0x97, 0x1A, 0x96, 0x19, 0x3B};
  std::copy(kInterrupt.begin(), kInterrupt.end(), bus.mem.begin() + 0x6000);
  Mc6801u4<Bus> cpu(bus);
  cpu.power_on();
  cpu.S = 0x01FF;
  const auto run_to_interrupt = [&] {
    const int before = bus.interrupts;
    for (int count = 0; count < 200 && bus.interrupts == before; ++count) {
      cpu.step();
    }
    return cpu.cycles();
  };
  const auto first = run_to_interrupt();
  CHECK(bus.last_vector == 0xFFF4);
  CHECK((first >= 0x40 && first < 0x40 + 16));
  cpu.step();
  CHECK(cpu.B == 0x13); // the second compare's flag, and the two bits that read as 1
  for (int count = 0; count < 3; ++count) {
    cpu.step();
  }
  CHECK((cpu.A & 0x10) == 0); // which a write after the look has cleared
  const auto second = run_to_interrupt();
  CHECK((second >= 0x60 && second < 0x60 + 32));
  std::uint8_t value = 0;
  CHECK((cpu.peek_internal(0x40, value) && value == 0x55));
  CHECK((cpu.peek_internal(0x18, value) && value == 0x33));
}

TEST_CASE("HD6301 bit operations, exchange and sleep", "[m6801][atarist]") {
  Bus bus;
  M6801<Bus, true> cpu(bus);
  cpu.power_on();
  cpu.X = 0x2000;
  cpu.set_d(0x4567);
  bus.mem[0x2001] = 0xab;
  const std::uint8_t program[] = {0x61, 0x0f, 1, 0x62, 0x80, 1, 0x65, 8, 1, 0x6b, 4, 1, 0x18, 0x1a};
  std::copy(std::begin(program), std::end(program), bus.mem.begin() + 0x1000);
  CHECK(cpu.step() == 7);
  CHECK(bus.mem[0x2001] == 11);
  CHECK(cpu.step() == 7);
  CHECK(bus.mem[0x2001] == 0x8b);
  CHECK(cpu.step() == 7);
  CHECK(cpu.step() == 5);
  CHECK(bus.mem[0x2001] == 0x83);
  CHECK((cpu.CC & Cpu::CC_Z) != 0);
  CHECK(cpu.step() == 2);
  CHECK(cpu.X == 0x4567);
  CHECK(cpu.d() == 0x2000);
  CHECK(cpu.step() == 4);
  CHECK(cpu.step() == 1);
  CHECK(cpu.PC == 0x100e);
}

struct Rig {
  Bus bus;
  Cpu cpu{bus};
  explicit Rig(std::initializer_list<std::uint8_t> code = {}) {
    bus.cpu = &cpu;
    bus.interrupts = 0;
    std::uint16_t a = 0x1000;
    for (auto b : code) {
      bus.mem[a++] = b;
    }
    cpu.PC = 0x1000;
    cpu.S = 0x0800;
    cpu.X = 0x2000;
    cpu.CC = 0;
  }
  int run_one() {
    const int c = cpu.step();
    bus.cycles += static_cast<std::uint64_t>(c);
    return c;
  }
  void run(std::initializer_list<std::uint8_t> code) {
    bus.mem[0x1000] = 0;
    std::uint16_t a = 0x1000;
    for (auto b : code) bus.mem[a++] = b;
    cpu.PC = 0x1000;
    run_one();
  }
};

constexpr std::uint8_t N = Cpu::CC_N, Z = Cpu::CC_Z, V = Cpu::CC_V, C = Cpu::CC_C, H = Cpu::CC_H, I = Cpu::CC_I;

// MAME's m6803 cycle table, as src/devices/cpu/m6800/m6801.cpp has it (XX = 4).
constexpr std::array<std::uint8_t, 256> kMameCycles = {
    4, 2, 4, 4, 3, 3, 2, 2, 3, 3, 2, 2, 2, 2, 2, 2,  2, 2, 4, 4, 4, 4, 2, 2, 4, 2, 4, 2, 4, 4, 4, 4,
    3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3,  3, 3, 4, 4, 3, 3, 3, 3, 5, 5, 3, 10, 4, 10, 9, 12,
    2, 4, 4, 2, 2, 4, 2, 2, 2, 2, 2, 4, 2, 2, 4, 2,  2, 4, 4, 2, 2, 4, 2, 2, 2, 2, 2, 4, 2, 2, 4, 2,
    6, 4, 4, 6, 6, 4, 6, 6, 6, 6, 6, 4, 6, 6, 3, 6,  6, 4, 4, 6, 6, 4, 6, 6, 6, 6, 6, 4, 6, 6, 3, 6,
    2, 2, 2, 4, 2, 2, 2, 2, 2, 2, 2, 2, 4, 6, 3, 3,  3, 3, 3, 5, 3, 3, 3, 3, 3, 3, 3, 3, 5, 5, 4, 4,
    4, 4, 4, 6, 4, 4, 4, 4, 4, 4, 4, 4, 6, 6, 5, 5,  4, 4, 4, 6, 4, 4, 4, 4, 4, 4, 4, 4, 6, 6, 5, 5,
    2, 2, 2, 4, 2, 2, 2, 2, 2, 2, 2, 2, 3, 4, 3, 3,  3, 3, 3, 5, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4,
    4, 4, 4, 6, 4, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5,  4, 4, 4, 6, 4, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5};

} // namespace

TEST_CASE("M6803: every opcode takes MAME's cycle count", "[m6801]") {
  for (int op = 0; op < 256; ++op) {
    Rig rig{static_cast<std::uint8_t>(op), 0x00, 0x10};
    const int n = rig.run_one();
    INFO("opcode $" << std::hex << op);
    CHECK(n == kMameCycles[static_cast<std::size_t>(op)]);
  }
}

TEST_CASE("M6803: the 6800 and 6801 instructions and their flags", "[m6801]") {
  // 8-bit ALU flags, defined results.
  {
    Rig r;
    r.cpu.A = 0x7F;
    r.run({0x8B, 0x01});  // ADDA #$01
    CHECK(r.cpu.A == 0x80);
    CHECK((r.cpu.CC & (N | Z | V | C | H)) == (H | N | V));
  }
  {
    Rig r;
    r.cpu.A = 0xFF;
    r.cpu.CC = C;
    r.run({0x89, 0x00});  // ADCA #$00
    CHECK(r.cpu.A == 0x00);
    CHECK((r.cpu.CC & (N | Z | V | C | H)) == (Z | C | H));
  }
  {
    Rig r;
    r.cpu.A = 0x00;
    r.run({0x80, 0x01});  // SUBA #$01
    CHECK(r.cpu.A == 0xFF);
    CHECK((r.cpu.CC & (N | Z | V | C)) == (N | C));
  }
  {
    Rig r;
    r.cpu.B = 0x10;
    r.cpu.CC = C;
    r.run({0xC2, 0x22});  // SBCB #$22 -> B=$10-1-$22 = $ED
    CHECK(r.cpu.B == 0xED);
    CHECK((r.cpu.CC & (N | Z | V | C)) == (N | C));
  }
  // Load, store, logic.
  {
    Rig r{0xC6, 0x55};  // LDB #$55
    r.run({0xC6, 0x55});
    CHECK(r.cpu.B == 0x55);
    CHECK((r.cpu.CC & (N | Z | V)) == 0);
    r.bus.mem[0x0123] = 0x0F;
    r.run({0xF4, 0x01, 0x23});  // ANDB $0123
    CHECK(r.cpu.B == 0x05);
    r.run({0xCA, 0xF0});  // ORB #$F0
    CHECK(r.cpu.B == 0xF5);
    r.run({0xF8, 0x01, 0x23});  // EORB $0123
    CHECK(r.cpu.B == 0xFA);
    CHECK((r.cpu.CC & (N | Z | V)) == N);
    r.run({0xC5, 0x0E});  // BITB #$0E: $FA & $0E = $0A
    CHECK((r.cpu.CC & (N | Z | V)) == 0);
  }
  // Unary operations on accumulator and memory.
  {
    Rig r;
    r.cpu.A = 0x80;
    r.run({0x40});  // NEGA
    CHECK(r.cpu.A == 0x80);
    CHECK((r.cpu.CC & (N | Z | V | C)) == (N | V | C));
    r.cpu.A = 0x55;
    r.run({0x43});  // COMA
    CHECK(r.cpu.A == 0xAA);
    CHECK((r.cpu.CC & (N | Z | V | C)) == (N | C));
    r.cpu.A = 0x81;
    r.run({0x44});  // LSRA
    CHECK(r.cpu.A == 0x40);
    CHECK((r.cpu.CC & (N | Z | V | C)) == (V | C));
    r.cpu.A = 0x01;
    r.cpu.CC = C;
    r.run({0x49});  // ROLA
    CHECK(r.cpu.A == 0x03);
    CHECK((r.cpu.CC & (N | Z | V | C)) == 0);
    r.cpu.B = 0x7F;
    r.run({0x5C});  // INCB
    CHECK(r.cpu.B == 0x80);
    CHECK((r.cpu.CC & (N | Z | V)) == (N | V));
    r.cpu.B = 0x80;
    r.run({0x5A});  // DECB
    CHECK(r.cpu.B == 0x7F);
    CHECK((r.cpu.CC & (N | Z | V)) == V);
    r.cpu.A = 0x12;
    r.run({0x4F});  // CLRA
    CHECK(r.cpu.A == 0);
    CHECK((r.cpu.CC & (N | Z | V | C)) == Z);
  }
  // Indexed RMW: ASL $05,X, COM, CLR.
  {
    Rig r;
    r.cpu.X = 0x3000;
    r.bus.mem[0x3005] = 0x81;
    r.run({0x68, 0x05});  // ASL $05,X
    CHECK(r.bus.mem[0x3005] == 0x02);
    CHECK((r.cpu.CC & (N | Z | V | C)) == (V | C));
    r.run({0x63, 0x05});  // COM $05,X
    CHECK(r.bus.mem[0x3005] == 0xFD);
    r.run({0x6F, 0x05});  // CLR $05,X
    CHECK(r.bus.mem[0x3005] == 0x00);
    CHECK((r.cpu.CC & (N | Z | V | C)) == Z);
  }
  // 16-bit operations and 6801 extras.
  {
    Rig r;
    r.cpu.A = 0x12;
    r.cpu.B = 0x34;
    r.run({0xC3, 0x00, 0x01});  // ADDD #$0001
    CHECK(r.cpu.d() == 0x1235);
    r.run({0x83, 0x00, 0x35});  // SUBD #$0035
    CHECK(r.cpu.d() == 0x1200);
    r.run({0xCE, 0x34, 0x56});  // LDX #$3456
    CHECK(r.cpu.X == 0x3456);
    r.run({0xCC, 0xAB, 0xCD});  // LDD #$ABCD
    CHECK(r.cpu.d() == 0xABCD);
    CHECK((r.cpu.CC & (N | Z | V)) == N);
    r.cpu.X = 0x3456;
    r.bus.mem[0x4000] = 0x34;
    r.bus.mem[0x4001] = 0x56;
    r.run({0xBC, 0x40, 0x00});  // CPX $4000: equal
    CHECK((r.cpu.CC & (Z | C)) == Z);
    r.bus.mem[0x4000] = 0xAB;
    r.bus.mem[0x4001] = 0xCE;
    r.run({0xB3, 0x40, 0x00});  // SUBD $4000: $ABCD - $ABCE = $FFFF
    CHECK(r.cpu.d() == 0xFFFF);
    CHECK((r.cpu.CC & (N | C)) == (N | C));
    r.run({0x8D, 0x02, 0x01, 0x00, 0x39});  // BSR +2: return address $1002, target $1004
    CHECK(r.cpu.PC == 0x1004);
    CHECK(r.cpu.S == 0x07FE);
    CHECK(r.bus.mem[0x0800] == 0x02);  // return address low
    CHECK(r.bus.mem[0x07FF] == 0x10);  // return address high
    r.cpu.X = 0x1000;
    r.cpu.B = 0x05;
    r.run({0x3A});  // ABX
    CHECK(r.cpu.X == 0x1005);
  }
  // MUL, DAA, ASLD/LSRD.
  {
    Rig r;
    r.cpu.A = 0x12;
    r.cpu.B = 0x34;
    r.run({0x3D});  // MUL
    CHECK(r.cpu.d() == 0x03A8);
    CHECK((r.cpu.CC & C) != 0);  // MAME: C set when bit 7 of the product is set
    r.cpu.A = 0x9A;
    r.cpu.CC = 0;
    r.run({0x19});  // DAA: $9A + $66 = $100 -> $00, C set
    CHECK(r.cpu.A == 0x00);
    CHECK((r.cpu.CC & (Z | C)) == (Z | C));
    r.cpu.A = 0x00;
    r.cpu.B = 0x81;
    r.cpu.CC = 0;
    r.run({0x04});  // LSRD
    CHECK(r.cpu.d() == 0x0040);
    CHECK((r.cpu.CC & C) != 0);
    r.cpu.A = 0x40;
    r.cpu.B = 0x00;
    r.run({0x05});  // ASLD
    CHECK(r.cpu.d() == 0x8000);
    CHECK((r.cpu.CC & N) != 0);
  }
  // Branches: BEQ taken/not, BGT signed.
  {
    Rig r{0x26, 0x02, 0x01, 0x01, 0x01};
    r.cpu.CC = Z;
    r.run_one();
    CHECK(r.cpu.PC == 0x1002);  // BNE not taken
    r.cpu.PC = 0x1000;
    r.cpu.CC = 0;
    r.run_one();
    CHECK(r.cpu.PC == 0x1004);  // BNE +2 taken
    r.cpu.PC = 0x1000;
    r.cpu.CC = N | V;
    r.run({0x2C, 0xFE});  // BGE -2: N xor V = 0 -> taken back to 0x1000
    CHECK(r.cpu.PC == 0x1000);
  }
  // Stack operations: PSHX, PSHB, PSHA then PULA, PULB, PULX.
  {
    Rig r{0x3C, 0x37, 0x36, 0x32, 0x33, 0x38};
    r.cpu.A = 0x11;
    r.cpu.B = 0x22;
    r.cpu.X = 0x3344;
    r.run_one();
    r.run_one();
    r.run_one();
    CHECK(r.cpu.S == 0x07FC);
    r.cpu.A = 0;
    r.cpu.B = 0;
    r.cpu.X = 0;
    r.run_one();
    r.run_one();
    r.run_one();
    CHECK(r.cpu.A == 0x11);
    CHECK(r.cpu.B == 0x22);
    CHECK(r.cpu.X == 0x3344);
    CHECK(r.cpu.S == 0x0800);
  }
  // JSR extended, RTS.
  {
    Rig r;
    r.bus.mem[0x4000] = 0x39;  // RTS
    r.cpu.PC = 0x1000;
    r.bus.mem[0x1000] = 0xBD;  // JSR $4000
    r.bus.mem[0x1001] = 0x40;
    r.bus.mem[0x1002] = 0x00;
    r.run_one();
    CHECK(r.cpu.PC == 0x4000);
    CHECK(r.cpu.S == 0x07FE);
    r.run_one();  // RTS
    CHECK(r.cpu.PC == 0x1003);
    CHECK(r.cpu.S == 0x0800);
  }
  // SWI, NMI and IRQ stacking/vectoring.
  {
    Rig r{0x3F};
    r.cpu.A = 0x55;
    r.cpu.CC = 0;
    r.run_one();
    CHECK(r.cpu.PC == 0x3000);
    CHECK(r.bus.last_vector == Cpu::kVecSwi);
    CHECK((r.cpu.CC & I) != 0);
    CHECK(r.cpu.S == 0x07F9);
    CHECK(r.bus.mem[0x07FC] == 0x55);  // A: PC(2), X(2), A(1) -> $07FC
  }
  {
    Rig r{0x01};
    r.cpu.CC = 0;
    r.bus.cpu = &r.cpu;
    r.cpu.set_nmi(true);
    const int n = r.run_one();
    CHECK(n == 12);
    CHECK(r.cpu.PC == 0x2000);
    CHECK(r.bus.last_vector == Cpu::kVecNmi);
    r.cpu.set_nmi(false);
  }
  {
    Rig r{0x01};
    r.cpu.CC = 0;
    r.cpu.set_irq(true);
    const int n = r.run_one();
    CHECK(n == 12);
    CHECK(r.cpu.PC == 0x4000);
    CHECK(r.bus.last_vector == Cpu::kVecIrq);
  }
  // TAP/TPA, CLV/SEV/CLC/SEC/CLI/SEI, RTI restores CC.
  {
    Rig r;
    r.cpu.A = N | Z | C | I;
    r.run({0x06});  // TAP
    CHECK(r.cpu.CC == (N | Z | C | I));
    r.run({0x07});  // TPA
    CHECK(r.cpu.A == (N | Z | C | I));
    r.cpu.CC = N | Z;
    r.run({0x0A});  // CLV
    r.run({0x0B});  // SEV
    CHECK((r.cpu.CC & V) != 0);
    r.run({0x0C});  // CLC
    CHECK((r.cpu.CC & C) == 0);
  }
}

TEST_CASE("M6803: internal RAM, ports and DDR", "[m6801]") {
  Rig r;
  // Write/read the internal 128-byte RAM at $0080-$00FF.
  r.cpu.PC = 0x1000;
  r.bus.mem[0x1000] = 0x86;  // LDA #$5A
  r.bus.mem[0x1001] = 0x5A;
  r.bus.mem[0x1002] = 0x97;  // STA $90
  r.bus.mem[0x1003] = 0x90;
  r.bus.mem[0x1004] = 0xB6;  // LDA $0090
  r.bus.mem[0x1005] = 0x00;
  r.bus.mem[0x1006] = 0x90;
  r.run_one();
  r.run_one();
  r.cpu.A = 0;
  r.run_one();
  CHECK(r.cpu.A == 0x5A);
  std::uint8_t peeked = 0;
  CHECK(r.cpu.peek_internal(0x0090, peeked));
  CHECK(peeked == 0x5A);
  CHECK_FALSE(r.cpu.peek_internal(0x4000, peeked));

  // Port 1: DDR output, data register readback and Link::port_out.
  r.cpu.PC = 0x1200;
  const std::vector<std::uint8_t> prog = {
      0x86, 0xFF,  // LDA #$FF
      0x97, 0x00,  // STA $00 (P1 DDR)
      0x86, 0xFE,  // LDA #$FE
      0x97, 0x02,  // STA $02 (P1 data)
      0x86, 0x00,  // LDA #$00
      0x97, 0x00,  // STA $00 (P1 DDR: input)
      0x96, 0x02,  // LDA $02 (P1 data read: external pins)
  };
  std::uint16_t a = 0x1200;
  for (auto b : prog) r.bus.mem[a++] = b;
  r.bus.port_in_values[0] = 0xA5;
  for (std::size_t i = 0; i < 7; ++i) r.run_one();
  CHECK(r.bus.port_out_value[0] == 0xFF);
  CHECK(r.bus.port_out_ddr[0] == 0x00);
  CHECK(r.cpu.A == 0xA5);
  // Port 2: cassette output on bit 0, and the DDR combine.
  r.cpu.PC = 0x1300;
  r.bus.mem[0x1300] = 0x86;  // LDA #$01
  r.bus.mem[0x1301] = 0x01;
  r.bus.mem[0x1302] = 0x97;  // STA $01 (P2 DDR)
  r.bus.mem[0x1303] = 0x01;
  r.bus.mem[0x1304] = 0x97;  // STA $03 (P2 data)
  r.bus.mem[0x1305] = 0x03;
  r.run_one();
  r.run_one();
  r.run_one();
  r.run_one();
  CHECK(r.bus.port_out_value[1] == 0x1F);
  CHECK(r.bus.port_out_ddr[1] == 0x01);
}

// A sender with a clock of its own, whose bits change only between instructions, as a machine that runs the chip an
// instruction at a time has them.
struct SerialBus : Bus {
  static constexpr bool kStartBitSync = true;
  std::int64_t start = 0;
  std::uint8_t byte = 0;
  std::int64_t now = 0;
  std::uint8_t port_in(int port) {
    if (port != 1) {
      return 0xff;
    }
    constexpr int kBit = 128;
    const auto bit = now < start ? 9 : (now - start) / kBit;
    const bool high = bit == 0 ? false : bit > 8 || ((byte >> (bit - 1)) & 1) != 0;
    return high ? 0xff : 0xf7;
  }
};

TEST_CASE("HD6301: a byte is received whole wherever its bits fall against the chip's clock", "[m6801][atarist]") {
  for (int offset = 0; offset < 128; ++offset) {
    SerialBus bus;
    M6801<SerialBus, true> cpu(bus);
    const std::uint8_t program[] = {0x86, 0x05, 0x97, 0x10, 0x86, 0x08, 0x97, 0x11}; // 128 cycles a bit; receive
    std::copy(std::begin(program), std::end(program), bus.mem.begin() + 0x1000);
    const auto loop = bus.mem.begin() + 0x1000 + std::size(program);
    const std::uint8_t kLoop[] = {0x01, 0x3d, 0x01, 0x01, 0x20, 0xfa}; // instructions of one, seven and three cycles
    std::copy(std::begin(kLoop), std::end(kLoop), loop);
    cpu.power_on();
    bus.start = 1000 + offset;
    bus.byte = 0x35;
    while (bus.now < bus.start + 1300) {
      bus.now += cpu.step();
    }
    INFO("offset " << offset);
    std::uint8_t status = 0;
    std::uint8_t received = 0;
    CHECK(cpu.peek_internal(0x11, status));
    CHECK(cpu.peek_internal(0x12, received));
    CHECK((status & 0xc0) == 0x80); // a byte, and neither an overrun nor a bad stop bit
    CHECK(received == 0x35);
  }
}

TEST_CASE("M6803: the free-running timer, output compare, overflow and input capture", "[m6801]") {
  // Write the counter high and low (a value) then read it back through the internal RAM.
  {
    Rig r;
    const std::vector<std::uint8_t> p = {
        0x86, 0x12, 0x97, 0x09,  // LDA #$12; STA $09 (CH)
        0x86, 0x34, 0x97, 0x0A,  // LDA #$34; STA $0A (CL)
        0x86, 0x00, 0x97, 0x0B,  // LDA #$00; STA $0B (OCRH)
        0x86, 0x20, 0x97, 0x0C,  // LDA #$20; STA $0C (OCRL)
        0x96, 0x09, 0x97, 0x80,  // LDA $09 (CH); STA $80
        0x96, 0x0A, 0x97, 0x81,  // LDA $0A (CL); STA $81
    };
    std::uint16_t a = 0x1000;
    for (auto b : p) r.bus.mem[a++] = b;
    r.cpu.PC = 0x1000;
    for (std::size_t i = 0; i < 12; ++i) r.run_one();
    std::uint8_t peeked = 0;
    REQUIRE(r.cpu.peek_internal(0x0080, peeked));
    CHECK(peeked == 0x12);
  }

  // Output compare: set OC=$0020, enable OCI (EOCI), clear I, and let the counter reach it.
  {
    Rig t;
    t.cpu.PC = 0x1000;
    // LDA #$00; STA $0B (OCRH); LDA #$20; STA $0C (OCRL); LDA #$08; STA $08 (TCSR: EOCI)
    const std::vector<std::uint8_t> p = {0x86, 0x00, 0x97, 0x0B, 0x86, 0x20, 0x97, 0x0C,
                                         0x86, 0x08, 0x97, 0x08, 0x0E, 0x01};
    std::uint16_t addr = 0x1000;
    for (auto b : p) t.bus.mem[addr++] = b;
    for (int i = 0; i < 7; ++i) t.run_one();
    CHECK(t.cpu.PC == 0x100D);  // after CLI
    CHECK((t.cpu.CC & I) == 0);  // CLI
    // Let the counter reach $0020 and take the vector.
    bool took = false;
    for (int i = 0; i < 40; ++i) {
      t.cpu.PC = 0x1015;  // NOP loop
      t.bus.mem[0x1015] = 0x01;
      t.run_one();
      if (t.cpu.PC == 0x6000) {
        took = true;
        break;
      }
    }
    CHECK(took);
    CHECK(t.bus.last_vector == Cpu::kVecOci);
  }

  // Overflow flag TOF and TOI vector.
  {
    Rig t;
    t.cpu.PC = 0x1000;
    // set counter to $FFF0 (CH=$FF, CL=$F0), write OCRH=$FF,OCRL=$FF? Instead OCR > counter so only overflow.
    // LDA #$FF; STA $0B; LDA #$FF; STA $0C? OCR=$FFFF would match at FFFF first.
    // OCR = $8000 (not reached), counter near $FFF0, then TOI with TCSR=$04 (ETOI).
    const std::vector<std::uint8_t> p = {0x86, 0x80, 0x97, 0x0B, 0x86, 0x00, 0x97, 0x0C,
                                         0x86, 0xFF, 0x97, 0x09, 0x86, 0xF0, 0x97, 0x0A,
                                         0x86, 0x04, 0x97, 0x08, 0x0E, 0x01};
    std::uint16_t addr = 0x1000;
    for (auto b : p) t.bus.mem[addr++] = b;
    for (int i = 0; i < 11; ++i) t.run_one();
    bool took = false;
    for (int i = 0; i < 60; ++i) {
      t.cpu.PC = 0x1020;
      t.bus.mem[0x1020] = 0x01;
      t.run_one();
      if (t.cpu.PC == 0x7000) {
        took = true;
        break;
      }
    }
    CHECK(took);
    CHECK(t.bus.last_vector == Cpu::kVecToi);
  }

  // Input capture: TCSR IEDG=1 (rising edge) and EICI=1; a rising edge on TIN latches the counter and vectors.
  {
    Rig t;
    t.cpu.CC = 0;
    t.bus.mem[0x1000] = 0x86;  // LDA #$12 (IEDG|EICI)
    t.bus.mem[0x1001] = 0x12;
    t.bus.mem[0x1002] = 0x97;  // STA $08
    t.bus.mem[0x1003] = 0x08;
    t.cpu.PC = 0x1000;
    t.run_one();
    t.run_one();
    t.cpu.set_tin(true);
    t.cpu.PC = 0x1010;
    t.bus.mem[0x1010] = 0x01;
    t.run_one();
    CHECK(t.cpu.PC == 0x5000);
    CHECK(t.bus.last_vector == Cpu::kVecIci);
  }
}

TEST_CASE("M6803: the disassembler", "[m6801]") {
  const auto dis = [](std::initializer_list<std::uint8_t> bytes) {
    std::array<std::uint8_t, 65536> mem{};
    std::uint16_t a = 0x1000;
    for (auto b : bytes) mem[a++] = b;
    return disassemble_m6801(0x1000, [&mem](std::uint16_t addr) { return mem[addr]; });
  };
  CHECK(dis({0x86, 0x12}).text == "LDA #$12");
  CHECK(dis({0x86, 0x12}).length == 2);
  CHECK(dis({0xB7, 0x12, 0x34}).text == "STA $1234");
  CHECK(dis({0xB7, 0x12, 0x34}).length == 3);
  CHECK(dis({0xA6, 0x05}).text == "LDA $05,X");
  CHECK(dis({0x96, 0x40}).text == "LDA $40");
  CHECK(dis({0xCC, 0xAB, 0xCD}).text == "LDD #$ABCD");
  CHECK(dis({0x3D}).text == "MUL");
  CHECK(dis({0x01}).length == 1);
  const auto bad = dis({0x00});
  CHECK(bad.text == "ILLEGAL");
  CHECK(bad.length == 1);
  const auto rel = dis({0x20, 0xFE});
  CHECK(rel.text == "BRA $1000");
  CHECK(rel.length == 2);
}

namespace {

// A bus that wires the Adam's OS3 strobe and the timestamped serial hooks, to exercise the 6801 additions.
struct HookBus {
  std::vector<std::uint8_t> mem = std::vector<std::uint8_t>(65536, 0);
  M6801<HookBus>* cpu = nullptr;
  std::uint8_t port_in_values[4] = {0xFF, 0xFF, 0xFF, 0xFF};
  std::vector<bool> os3_levels;
  std::vector<std::pair<bool, std::int64_t>> tx_events;
  std::uint64_t cycles = 0;
  std::uint16_t last_vector = 0;
  int interrupts = 0;

  HookBus() {
    mem[0xFFFE] = 0x10;
    mem[0xFFFF] = 0x00;
    mem[0xFFF8] = 0x40;
    mem[0xFFF9] = 0x00;
  }
  std::uint8_t read(std::uint16_t a) { return mem[a]; }
  void write(std::uint16_t a, std::uint8_t v) { mem[a] = v; }
  void instruction_start(std::uint16_t) {}
  void interrupt_taken(std::uint16_t v) {
    ++interrupts;
    last_vector = v;
  }
  std::uint8_t port_in(int port) { return port_in_values[port & 3]; }
  void port_out(int, std::uint8_t, std::uint8_t) {}
  void io_write(std::uint16_t, std::uint8_t) {}
  void os3(bool level) { os3_levels.push_back(level); }
  void serial_tx_event(bool high, std::int64_t time) { tx_events.emplace_back(high, time); }
  bool serial_rx_at(std::int64_t) { return true; }
};

struct HookRig {
  HookBus bus;
  M6801<HookBus> cpu{bus};
  explicit HookRig(std::initializer_list<std::uint8_t> code = {}) {
    bus.cpu = &cpu;
    std::uint16_t a = 0x1000;
    for (auto b : code)
      bus.mem[a++] = b;
    cpu.PC = 0x1000;
    cpu.S = 0x0800;
    cpu.X = 0x2000;
    cpu.CC = 0;
    bus.interrupts = 0;
    bus.last_vector = 0;
  }
  void run(std::initializer_list<std::uint8_t> code) {
    std::uint16_t a = 0x1000;
    for (auto b : code) {
      bus.mem[a++] = b;
    }
    cpu.PC = 0x1000;
    while (cpu.PC < a) {
      bus.cycles += static_cast<std::uint64_t>(cpu.step());
    }
  }
  void run_one() { bus.cycles += static_cast<std::uint64_t>(cpu.step()); }
};

} // namespace

TEST_CASE("M6803: IS3 latches port 3 and raises the masked IRQ2 flag, and OS3 strobes port 3 accesses", "[m6801]") {
  HookRig r;
  // LE and IS3 enable set: a rising IS3 edge after an instruction latches the pins and sets the flag.
  r.run({0x86, 0x48, 0x97, 0x0F}); // LDA #$48; STA $0F (P3CSR: LE | IS3 enable)
  r.cpu.CC = Cpu::CC_I;            // mask IRQ2 while reading the latched value and flag
  r.bus.port_in_values[2] = 0x5A;
  r.cpu.PC = 0x1100;
  r.bus.mem[0x1100] = 0x01; // NOP: the deferred IS3 latch takes effect at its end
  r.cpu.set_is3(true);
  r.run_one();
  CHECK(r.cpu.PC == 0x1101);
  // Reading the CSR shows LE, enable and IS3 flag; reading P3 gets the latched value; the flag clears.
  std::uint16_t a = 0x1101;
  for (auto b : {0x96, 0x0F, 0x97, 0x90, 0x96, 0x06, 0x97, 0x91, 0x96, 0x0F, 0x97, 0x92}) {
    r.bus.mem[a++] = static_cast<std::uint8_t>(b);
  }
  for (int i = 0; i < 6; ++i) {
    r.run_one();
  }
  std::uint8_t csr = 0, data = 0, csr2 = 0;
  REQUIRE(r.cpu.peek_internal(0x90, csr));
  REQUIRE(r.cpu.peek_internal(0x91, data));
  REQUIRE(r.cpu.peek_internal(0x92, csr2));
  CHECK(csr == 0xC8);
  CHECK(data == 0x5A);
  CHECK(csr2 == 0x48);
  r.cpu.set_is3(false);

  // With I clear, the IS3 flag alone vectors through IRQ2 ($FFF8); with I set it does not.
  HookRig irq;
  irq.run({0x86, 0x48, 0x97, 0x0F, 0x01}); // LE | IS3 enable; NOP
  irq.bus.port_in_values[2] = 0x33;
  irq.cpu.PC = 0x1100;
  irq.bus.mem[0x1100] = 0x01;
  irq.cpu.set_is3(true);
  irq.run_one(); // NOP -> latch and flag
  irq.cpu.PC = 0x1101;
  irq.bus.mem[0x1101] = 0x01;
  irq.run_one(); // takes IRQ2
  CHECK(irq.bus.interrupts == 1);
  CHECK(irq.bus.last_vector == 0xFFF8);
  CHECK(irq.cpu.PC == 0x4000);

  HookRig masked;
  masked.run({0x86, 0x48, 0x97, 0x0F}); // LE | IS3 enable
  masked.cpu.CC = Cpu::CC_I;
  masked.bus.port_in_values[2] = 0x33;
  masked.cpu.PC = 0x1100;
  masked.bus.mem[0x1100] = 0x01;
  masked.cpu.set_is3(true);
  masked.run_one();
  masked.cpu.PC = 0x1101;
  masked.bus.mem[0x1101] = 0x01;
  masked.run_one();
  CHECK(masked.bus.interrupts == 0);

  // OS3: writing port 3 with OSS set, and reading it with OSS clear, each strobe the link.
  HookRig os;
  os.run({0x86, 0x10, 0x97, 0x0F}); // LDA #$10; STA $0F (OSS = 1)
  os.bus.os3_levels.clear();
  os.run({0x86, 0xAA, 0x97, 0x06}); // LDA #$AA; STA $06 (P3 write: OS3 pulses)
  CHECK(os.bus.os3_levels == std::vector<bool>{true, false});
  os.run({0x86, 0x00, 0x97, 0x0F}); // OSS = 0
  os.bus.os3_levels.clear();
  os.run({0x96, 0x06}); // LDA $06 (P3 read: OS3 pulses)
  CHECK(os.bus.os3_levels == std::vector<bool>{true, false});

  // Timestamped serial: changing TXD on port 2 bit 4 reports the level with the cycle time.
  HookRig tx;
  tx.run({0x86, 0x10, 0x97, 0x01}); // P2 DDR: bit 4 output
  tx.run({0x86, 0x00, 0x97, 0x03}); // P2 data: TXD low
  tx.run({0x86, 0x10, 0x97, 0x03}); // P2 data: TXD high
  REQUIRE(tx.bus.tx_events.size() == 2);
  CHECK(tx.bus.tx_events[0].first == false);
  CHECK(tx.bus.tx_events[1].first == true);
  CHECK(tx.bus.tx_events[0].second < tx.bus.tx_events[1].second);
}

// ---- the MC6800 ----

namespace {

// A machine around an MC6800, which needs no ports of its Link.
struct Bus6800 {
  std::array<std::uint8_t, 0x10000> memory{};
  std::uint8_t read(std::uint16_t address) { return memory[address]; }
  void write(std::uint16_t address, std::uint8_t value) { memory[address] = value; }
  void instruction_start(std::uint16_t) {}
  void interrupt_taken(std::uint16_t) {}
};

template <class Cpu>
struct RigOf {
  Bus6800 bus;
  Cpu cpu{bus};

  explicit RigOf(std::initializer_list<int> program) {
    std::size_t at = 0x1000;
    for (const int byte : program) {
      bus.memory[at++] = static_cast<std::uint8_t>(byte);
    }
    bus.memory[0xFFF8] = 0x20;
    bus.memory[0xFFFC] = 0x30;
    bus.memory[0xFFFE] = 0x10;
    cpu.power_on();
    cpu.S = 0x01FF;
  }
  int run(int instructions) {
    int cycles = 0;
    for (int count = 0; count < instructions; ++count) {
      cycles += cpu.step();
    }
    return cycles;
  }
};
using Rig6800 = RigOf<M6800<Bus6800>>;
using Rig8861 = RigOf<vitrine::devices::Mb8861<Bus6800>>;

} // namespace

TEST_CASE("MC6800: the data sheet's cycles", "[m6800]") {
  struct Timing {
    std::uint8_t opcode;
    int cycles;
  };
  static constexpr Timing kTimings[] = {
      {0x01, 2}, {0x06, 2}, {0x08, 4}, {0x09, 4},  {0x0F, 2},  {0x19, 2}, {0x1B, 2}, {0x20, 4},  {0x26, 4}, {0x27, 4},
      {0x30, 4}, {0x31, 4}, {0x32, 4}, {0x34, 4},  {0x35, 4},  {0x36, 4}, {0x39, 5}, {0x3B, 10}, {0x3F, 12}, {0x40, 2},
      {0x5F, 2}, {0x63, 7}, {0x6D, 7}, {0x6E, 4},  {0x6F, 7},  {0x7C, 6}, {0x7E, 3}, {0x7F, 6},  {0x80, 2}, {0x8C, 3},
      {0x8D, 8}, {0x8E, 3}, {0x90, 3}, {0x97, 4},  {0x9C, 4},  {0x9E, 4}, {0x9F, 5}, {0xA0, 5},  {0xA7, 6}, {0xAC, 6},
      {0xAD, 8}, {0xAE, 6}, {0xAF, 7}, {0xB0, 4},  {0xB7, 5},  {0xBC, 5}, {0xBD, 9}, {0xBE, 5},  {0xBF, 6}, {0xC6, 2},
      {0xCE, 3}, {0xD7, 4}, {0xDE, 4}, {0xDF, 5},  {0xE7, 6},  {0xEE, 6}, {0xEF, 7}, {0xF7, 5},  {0xFE, 5}, {0xFF, 6}};
  for (const auto& timing : kTimings) {
    Rig6800 rig{timing.opcode, 0x00, 0x10};
    INFO("opcode " << static_cast<int>(timing.opcode));
    CHECK(rig.cpu.step() == timing.cycles);
    CHECK(rig.cpu.instruction_cycles() == timing.cycles);
  }
}

TEST_CASE("MC6800: the 6801's instructions do nothing", "[m6800]") {
  for (const int opcode : {0x04, 0x05, 0x38, 0x3A, 0x3C, 0x3D, 0x83, 0x93, 0x9D, 0xC3, 0xCC, 0xDC, 0xDD, 0xED, 0xF3}) {
    Rig6800 rig{opcode, 0x12, 0x34};
    rig.cpu.set_d(0x1234);
    rig.cpu.X = 0x5678;
    INFO("opcode " << opcode);
    CHECK(rig.cpu.step() == 2);
    CHECK(rig.cpu.PC == 0x1001);
    CHECK(rig.cpu.d() == 0x1234);
    CHECK(rig.cpu.X == 0x5678);
    CHECK(rig.cpu.S == 0x01FF);
  }
}

TEST_CASE("MC6800: CPX compares the high bytes for N and V, and leaves C", "[m6800]") {
  Rig6800 rig{0x0D, 0x8C, 0x12, 0x01, 0x8C, 0x13, 0x00, 0x8C, 0x12, 0x00, 0x8C, 0x92, 0x00};
  rig.cpu.X = 0x1200;
  CHECK(rig.run(2) == 5);
  CHECK((rig.cpu.CC & 0x0F) == C);
  rig.run(1);
  CHECK((rig.cpu.CC & 0x0F) == (N | C));
  rig.run(1);
  CHECK((rig.cpu.CC & 0x0F) == (Z | C));
  rig.run(1);
  CHECK((rig.cpu.CC & 0x0F) == (N | V | C));
}

TEST_CASE("MC6800: the low addresses are the machine's", "[m6800]") {
  Rig6800 rig{0x86, 0x5A, 0x97, 0x02, 0x97, 0x90, 0xD6, 0x02};
  CHECK(rig.run(4) == 2 + 4 + 4 + 3);
  CHECK(rig.bus.memory[0x02] == 0x5A);
  CHECK(rig.bus.memory[0x90] == 0x5A);
  CHECK(rig.cpu.B == 0x5A);
}

TEST_CASE("MC6800: DAA after adding any two digits pairs", "[m6800]") {
  int wrong = 0;
  for (int left = 0; left < 100; ++left) {
    for (int right = 0; right < 100; ++right) {
      Rig6800 rig{0x1B, 0x19};
      rig.cpu.A = static_cast<std::uint8_t>((left / 10) << 4 | (left % 10));
      rig.cpu.B = static_cast<std::uint8_t>((right / 10) << 4 | (right % 10));
      rig.run(2);
      const int sum = left + right;
      const int digits = ((sum / 10) % 10) << 4 | (sum % 10);
      wrong += rig.cpu.A != digits || ((rig.cpu.CC & C) != 0) != (sum > 99) ? 1 : 0;
    }
  }
  CHECK(wrong == 0);
}

TEST_CASE("MC6800: interrupts, WAI and the state", "[m6800]") {
  Rig6800 rig{0x0E, 0x01, 0x3E, 0x01}; // CLI, NOP, WAI, NOP
  rig.bus.memory[0x2000] = 0x3B;       // RTI
  rig.cpu.set_d(0x1122);
  rig.cpu.X = 0x3344;
  rig.cpu.set_irq(true);
  CHECK(rig.run(3) == 2 + 2 + 12); // the instruction after CLI comes first
  CHECK(rig.cpu.PC == 0x2000);
  CHECK((rig.cpu.CC & I) != 0);
  CHECK(rig.bus.memory[0x1FF] == 0x02);
  CHECK(rig.bus.memory[0x1FD] == 0x44);
  CHECK(rig.bus.memory[0x1FB] == 0x11);
  CHECK(rig.bus.memory[0x1FA] == 0x22);
  CHECK((rig.bus.memory[0x1F9] & 0xC0) == 0xC0);
  rig.cpu.set_irq(false);
  CHECK(rig.run(2) == 10 + 9);
  CHECK(rig.run(3) == 3);
  CHECK(rig.cpu.waiting());

  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  rig.cpu.sync_state(writer);
  rig.cpu.power_on();
  auto reader = vitrine::emu::StateArchive::reader(saved);
  rig.cpu.sync_state(reader);
  CHECK(rig.cpu.waiting());
  rig.cpu.set_irq(true);
  CHECK(rig.run(1) == 4);
  CHECK(rig.cpu.S == 0x01F8);
  rig.cpu.set_irq(false);
  rig.cpu.set_nmi(true);
  CHECK(rig.run(1) == 12);
  CHECK(rig.cpu.PC == 0x3000);
}

TEST_CASE("MB8861: a mask on an indexed byte", "[m6800][mb8861]") {
  constexpr std::uint8_t kFlags = N | Z | V;
  Rig8861 rig{0x71, 0x0F, 0x02, 0x72, 0x80, 0x02, 0x75, 0x85, 0x02, 0x7B, 0x03, 0x03, 0x7B, 0x30, 0x03, 0x7B, 0x0C, 0x03};
  rig.cpu.X = 0x0400;
  rig.bus.memory[0x0402] = 0xF5;
  rig.bus.memory[0x0403] = 0x34;
  CHECK(rig.run(1) == 8);
  CHECK(rig.bus.memory[0x0402] == 0x05);
  CHECK((rig.cpu.CC & kFlags) == N);
  CHECK(rig.run(1) == 8);
  CHECK(rig.bus.memory[0x0402] == 0x85);
  CHECK((rig.cpu.CC & kFlags) == N);
  CHECK(rig.run(1) == 8);
  CHECK(rig.bus.memory[0x0402] == 0x00);
  CHECK((rig.cpu.CC & kFlags) == Z);
  CHECK(rig.run(1) == 7);
  CHECK((rig.cpu.CC & kFlags) == Z);
  CHECK(rig.run(1) == 7);
  CHECK((rig.cpu.CC & kFlags) == V);
  CHECK(rig.run(1) == 7);
  CHECK((rig.cpu.CC & kFlags) == N);
  CHECK(rig.bus.memory[0x0403] == 0x34);
  CHECK(rig.cpu.PC == 0x1012);
}

TEST_CASE("MB8861: ADX", "[m6800][mb8861]") {
  Rig8861 rig{0xEC, 0xFF, 0xFC, 0x04, 0x00};
  rig.cpu.X = 0x1234;
  rig.bus.memory[0x0400] = 0xEC;
  rig.bus.memory[0x0401] = 0xCD;
  CHECK(rig.run(1) == 4);
  CHECK(rig.cpu.X == 0x1333);
  CHECK((rig.cpu.CC & (N | Z | V | C)) == 0);
  CHECK(rig.run(1) == 7);
  CHECK(rig.cpu.X == 0x0000);
  CHECK((rig.cpu.CC & (N | Z | V | C)) == (Z | C));
}

TEST_CASE("M6803: reset gives the documented zeroed I/O starting values", "[m6801]") {
  Bus bus;
  Cpu cpu(bus);
  cpu.power_on();

  std::uint8_t value = 0;
  REQUIRE(cpu.peek_internal(0x08, value));
  CHECK(value == 0x00); // timer control and flags all clear
  REQUIRE(cpu.peek_internal(0x09, value));
  CHECK(value == 0x00); // reset counter is zero
  REQUIRE(cpu.peek_internal(0x0A, value));
  CHECK(value == 0x00);
  REQUIRE(cpu.peek_internal(0x11, value));
  CHECK(value == 0x20); // TDRE is set; receiver and transmitter are otherwise idle
  REQUIRE(cpu.peek_internal(0x14, value));
  CHECK(value == 0x7F); // RAM control reset keep-out bits plus enabled RAM
  CHECK(cpu.PC == 0x1000);
}

TEST_CASE("MB8861: the MC6800's instructions are as they were", "[m6800][mb8861]") {
  Rig8861 rig{0x86, 0x41, 0x4C, 0x71}; // LDA A #41h, INC A
  CHECK(rig.run(2) == 4);
  CHECK(rig.cpu.A == 0x42);
}

TEST_CASE("M6803: reset clears I/O but keeps internal RAM", "[m6801]") {
  Rig rig;
  rig.cpu.power_on();
  CHECK(rig.cpu.poke_internal(0x0090, 0x5A));
  rig.cpu.PC = 0x1000;
  rig.bus.mem[0x1000] = 0x86;
  rig.bus.mem[0x1001] = 0xFF;
  rig.bus.mem[0x1002] = 0x97;
  rig.bus.mem[0x1003] = 0x00;
  rig.bus.mem[0x1004] = 0x86;
  rig.bus.mem[0x1005] = 0x02;
  rig.bus.mem[0x1006] = 0x97;
  rig.bus.mem[0x1007] = 0x11;
  for (int count = 0; count < 4; ++count) {
    rig.run_one();
  }

  rig.cpu.reset();
  std::uint8_t value = 0;
  REQUIRE(rig.cpu.peek_internal(0x0090, value));
  CHECK(value == 0x5A);
  REQUIRE(rig.cpu.peek_internal(0x0008, value));
  CHECK(value == 0);
  REQUIRE(rig.cpu.peek_internal(0x0011, value));
  CHECK(value == 0x20); // TDRE is set after reset
  CHECK(rig.cpu.PC == 0x1000);
}

TEST_CASE("M6803: serial reset status and transmit register are set in the right registers", "[m6801]") {
  Rig rig;
  rig.cpu.power_on();
  rig.cpu.PC = 0x1000;
  const std::uint8_t program[] = {0x86, 0x04, 0x97, 0x10, 0x86, 0x02, 0x97, 0x11, 0x86, 0x55, 0x97, 0x13};
  std::copy(std::begin(program), std::end(program), rig.bus.mem.begin() + 0x1000);
  for (std::size_t count = 0; count < 6; ++count) {
    rig.run_one();
  }

  std::uint8_t rmcr = 0;
  std::uint8_t trcsr = 0;
  REQUIRE(rig.cpu.peek_internal(0x0010, rmcr));
  REQUIRE(rig.cpu.peek_internal(0x0011, trcsr));
  CHECK(rmcr == 0x04);
  CHECK(trcsr == 0x22); // TDRE and transmit-enable
}
