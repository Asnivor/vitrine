// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The MCS-48 (devices/cpu/mcs48): arithmetic and decimal adjust, calls and DJNZ, the timer's interrupt, the ports'
// quasi-bidirectional reads, conditional jumps within the page, the register banks and the stack.

#include "devices/cpu/mcs48/mcs48.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <initializer_list>
#include <utility>
#include <vector>

namespace {

using namespace vitrine::devices;

struct Pins {
  std::uint8_t p1_in = 0xFF, p2_in = 0xFF, bus = 0xFF;
  std::uint8_t p1_out = 0, p2_out = 0, bus_out_v = 0;
  bool t0v = false, t1v = false, irq_line = false;
};

struct TestLink {
  Pins* pins;
  std::uint8_t port_in(int p) { return p == 1 ? pins->p1_in : pins->p2_in; }
  void port_out(int p, std::uint8_t v) { (p == 1 ? pins->p1_out : pins->p2_out) = v; }
  std::uint8_t bus_in() { return pins->bus; }
  void bus_out(std::uint8_t v) { pins->bus_out_v = v; }
  bool t0() { return pins->t0v; }
  bool t1() { return pins->t1v; }
  bool irq() { return pins->irq_line; }
};

std::vector<std::uint8_t> program(std::initializer_list<std::pair<int, std::vector<std::uint8_t>>> parts) {
  std::vector<std::uint8_t> rom(1024, 0);
  for (const auto& [at, bytes] : parts) {
    for (std::size_t i = 0; i < bytes.size(); ++i) {
      rom[static_cast<std::size_t>(at) + i] = bytes[i];
    }
  }
  return rom;
}

int run(Mcs48<TestLink>& cpu, int cycles) {
  int done = 0;
  while (done < cycles) {
    done += cpu.step();
  }
  return done;
}

} // namespace

TEST_CASE("MCS-48: arithmetic, DA, CALL, DJNZ and RET", "[mcs48]") {
  const auto rom = program({{0x000, {0x23, 0x25, 0x03, 0x38, 0x57, 0xA8, 0xB9, 0x05, 0x14, 0x20, 0x04, 0x0A}},
                            {0x020, {0x17, 0xE9, 0x20, 0x83}}});
  Pins pins;
  Mcs48<TestLink> cpu(TestLink{&pins}, rom);
  cpu.reset();
  run(cpu, 100);
  CHECK(cpu.reg(0) == 0x63); // 25 + 38 in BCD
  CHECK(cpu.a() == 0x68);
  CHECK(cpu.reg(1) == 0);
  CHECK(cpu.pc() == 0x00A);
  CHECK((cpu.psw() & 7) == 0); // the stack back where it began
}

TEST_CASE("MCS-48: cycle counts", "[mcs48]") {
  // NOP (1), MOV A,# (2), JMP (2), DJNZ (2), INC A (1), MOVP3 (2)
  const auto rom = program({{0x000, {0x00, 0x23, 0x01, 0x17, 0xE3, 0x04, 0x00}}});
  Pins pins;
  Mcs48<TestLink> cpu(TestLink{&pins}, rom);
  cpu.reset();
  CHECK(cpu.step() == 1);
  CHECK(cpu.step() == 2);
  CHECK(cpu.step() == 1);
  CHECK(cpu.step() == 2);
  CHECK(cpu.step() == 2);
  CHECK(cpu.pc() == 0);
}

TEST_CASE("MCS-48: the timer interrupts on overflow; RETR returns", "[mcs48]") {
  // JMP 010; at 007: INC R0, RETR; at 010: MOV A,#FE; MOV T,A; EN TCNTI; STRT T; JMP 015
  const auto rom = program({{0x000, {0x04, 0x10}}, {0x007, {0x18, 0x93}}, {0x010, {0x23, 0xFE, 0x62, 0x25, 0x55, 0x04, 0x15}}});
  Pins pins;
  Mcs48<TestLink> cpu(TestLink{&pins}, rom);
  cpu.reset();
  run(cpu, 40);
  CHECK(cpu.reg(0) == 0); // FE -> FF after 32 cycles
  run(cpu, 60);
  CHECK(cpu.reg(0) == 1); // FF -> 00: one interrupt
  CHECK(cpu.timer() < 4);
  run(cpu, 1000);
  CHECK(cpu.reg(0) == 1); // the next overflow is 256 x 32 cycles away
  CHECK(cpu.pc() >= 0x015);
}

TEST_CASE("MCS-48: a loop that waits for the timer sees its overflow with the late read", "[mcs48]") {
  // the timer's interrupt sets it to FE and lasts for 38 cycles of the 64; at 025 the program waits for a value that
  // isn't FF, as the Kaypro's keyboard does
  const auto rom = program({{0x000, {0x04, 0x20}},
                            {0x007, {0xD5, 0xAF, 0x23, 0xFE, 0x62, 0xBE, 0x0D, 0xEE, 0x0E, 0xFF, 0x93}},
                            {0x020, {0x23, 0xFF, 0x62, 0x55, 0x25}},
                            {0x025, {0x42, 0x03, 0x01, 0xF6, 0x25, 0xBA, 0x01, 0x04, 0x2C}}});
  for (const bool late : {false, true}) {
    INFO(late);
    Pins pins;
    Mcs48<TestLink> cpu(TestLink{&pins}, rom);
    cpu.set_timer_read_late(late);
    cpu.reset();
    run(cpu, 5000);
    CHECK(cpu.ram()[2] == (late ? 1 : 0));
  }
}

TEST_CASE("MCS-48: ports read their pins ANDed with the latch; BUS and the test pins", "[mcs48]") {
  // OUTL P1,A (A = F0); IN A,P1; MOV R2,A; INS A,BUS; MOV R3,A; JT1 +; MOV R4,#1; JNT0 +; MOV R5,#1; JMP
  const auto rom = program({{0x000,
                             {0x23, 0xF0, 0x39, 0x09, 0xAA, 0x08, 0xAB, 0x56, 0x0B, 0xBC, 0x01, 0x26, 0x0F, 0xBD, 0x01,
                              0x04, 0x0F}}});
  Pins pins;
  pins.p1_in = 0x3C;
  pins.bus = 0x5A;
  pins.t1v = true;
  Mcs48<TestLink> cpu(TestLink{&pins}, rom);
  cpu.reset();
  run(cpu, 30);
  CHECK(pins.p1_out == 0xF0);
  CHECK(cpu.reg(2) == 0x30);
  CHECK(cpu.reg(3) == 0x5A);
  CHECK(cpu.reg(4) == 0); // JT1 taken
  CHECK(cpu.reg(5) == 0); // JNT0 taken
}

TEST_CASE("MCS-48: register bank 1, @R indirection and the external interrupt", "[mcs48]") {
  // SEL RB1; MOV R0,#30; MOV @R0,#77; SEL RB0; EN I; loop: JMP; at 003: MOV A,#99; RETR
  const auto rom =
      program({{0x000, {0x04, 0x10}}, {0x003, {0x23, 0x99, 0x93}}, {0x010, {0xD5, 0xB8, 0x30, 0xB0, 0x77, 0xC5, 0x05, 0x04, 0x17}}});
  Pins pins;
  Mcs48<TestLink> cpu(TestLink{&pins}, rom);
  cpu.reset();
  run(cpu, 20);
  CHECK(cpu.ram()[24] == 0x30);
  CHECK(cpu.ram()[0x30] == 0x77);
  CHECK(cpu.a() == 0);
  pins.irq_line = true;
  run(cpu, 6);
  CHECK(cpu.a() == 0x99);
}

TEST_CASE("MCS-48: the UPI-41's host interface: DBB, IBF, OBF, F1 and STS", "[mcs48]") {
  // 000: JNIBF 000; IN A,DBB; JF1 00A; INC A; OUT DBB,A; JMP 000;  00A: MOV STS,A; JMP 000
  const auto rom = program({{0x000, {0xD6, 0x00, 0x22, 0x76, 0x0A, 0x17, 0x02, 0x04, 0x00}}, {0x00A, {0x90, 0x04, 0x00}}});
  Pins pins;
  Mcs48<TestLink> cpu(TestLink{&pins}, rom, 64, Mcs48<TestLink>::Variant::Upi41);
  cpu.reset();
  run(cpu, 20);
  CHECK((cpu.host_read(true) & 0x03) == 0); // nothing either way
  cpu.host_write(false, 0x41);              // data: A0 low, F1 clear
  CHECK((cpu.host_read(true) & 0x02) == 0x02);
  run(cpu, 20);
  const auto st = cpu.host_read(true);
  CHECK((st & 0x01) == 0x01); // OBF
  CHECK((st & 0x0A) == 0);    // IBF taken, F1 clear
  CHECK(cpu.host_read(false) == 0x42);
  CHECK((cpu.host_read(true) & 0x01) == 0);
  cpu.host_write(true, 0xA5); // a command: F1 set, and the program puts it in STS's top bits
  run(cpu, 20);
  CHECK((cpu.host_read(true) & 0xF8) == 0xA8);
}

TEST_CASE("MCS-48: MOVD puts its code, then its data on P2 with PROG low", "[mcs48]") {
  // MOV A,#35; MOVD P5,A; MOVD A,P6
  const auto rom = program({{0x000, {0x23, 0x35, 0x3D, 0x0E}}});
  struct Expander {
    std::vector<int> seen; // P2's low half and PROG at each change
    std::uint8_t port_2 = 0xFF;
    bool level = true;
  };
  struct ExpanderLink {
    Expander* expander;
    std::uint8_t port_in(int /*port*/) { return 0xF9; }
    void port_out(int port, std::uint8_t value) {
      if (port == 2) {
        expander->port_2 = value;
        note();
      }
    }
    void prog(bool level) {
      expander->level = level;
      note();
    }
    void note() { expander->seen.push_back((expander->level ? 0x100 : 0) | (expander->port_2 & 0x0F)); }
    std::uint8_t bus_in() { return 0xFF; }
    void bus_out(std::uint8_t) {}
    bool t0() { return false; }
    bool t1() { return false; }
    bool irq() { return false; }
  };
  Expander expander;
  Mcs48<ExpanderLink> cpu(ExpanderLink{&expander}, rom);
  cpu.reset();
  expander.seen.clear();
  cpu.step();
  CHECK(cpu.step() == 2);
  CHECK(expander.seen == std::vector<int>{0x105, 0x005, 0x005, 0x105});
  expander.seen.clear();
  cpu.step();
  CHECK(expander.seen == std::vector<int>{0x102, 0x002, 0x00F, 0x10F});
  CHECK(cpu.a() == 0x09);
}

TEST_CASE("MCS-48: EN FLAGS puts OBF and IBF on port 2", "[mcs48]") {
  // MOV A,#7F; OUTL P2,A; EN FLAGS; OUT DBB,A; JMP 005
  const auto rom = program({{0x000, {0x23, 0x7F, 0x3A, 0xF5, 0x02, 0x04, 0x05}}});
  Pins pins;
  Mcs48<TestLink> cpu(TestLink{&pins}, rom, 64, Mcs48<TestLink>::Variant::Upi41);
  cpu.reset();
  run(cpu, 4);
  CHECK(cpu.p2_pins() == 0x7F); // the latch, before EN FLAGS
  run(cpu, 1);
  CHECK(cpu.p2_pins() == 0x6F);
  run(cpu, 1);
  CHECK(cpu.p2_pins() == 0x7F);
  CHECK(cpu.host_read(false) == 0x7F);
  CHECK(cpu.p2_pins() == 0x6F);
  cpu.host_write(false, 0);
  CHECK(cpu.p2_pins() == 0x4F);
}

TEST_CASE("MCS-48: a machine may say how the last cycle found the interrupt's pin", "[mcs48]") {
  struct SampledLink : TestLink {
    bool* sampled;
    bool irq_sampled() { return *sampled; }
  };
  // EN I, then a loop; the interrupt's routine sets A
  const auto rom = program({{0x000, {0x05, 0x04, 0x01}}, {0x003, {0x23, 0x77, 0x04, 0x05}}});
  Pins pins;
  bool sampled = false;
  Mcs48<SampledLink> cpu(SampledLink{{&pins}, &sampled}, rom);
  cpu.reset();
  pins.irq_line = true;
  for (int i = 0; i < 10; ++i) {
    cpu.step();
  }
  CHECK(cpu.a() == 0);
  sampled = true;
  for (int i = 0; i < 3; ++i) {
    cpu.step();
  }
  CHECK(cpu.a() == 0x77);
}

TEST_CASE("MCS-48: the 8021 has port 0 in place of the bus, and fewer instructions", "[mcs48]") {
  // MOV A,#5A; OUTL P0,A; IN A,P0; then what isn't there: EN I, SEL RB1, DEC R0
  const auto rom = program({{0x000, {0x23, 0x5A, 0x90, 0x08, 0x05, 0xD5, 0xC8}}});
  Pins pins;
  pins.bus = 0x3F;
  Mcs48<TestLink> cpu(TestLink{&pins}, rom, 64, Mcs48<TestLink>::Variant::I8021);
  cpu.reset();
  CHECK(pins.bus_out_v == 0xFF);
  CHECK(run(cpu, 4) == 4);
  CHECK(pins.bus_out_v == 0x5A);
  CHECK(run(cpu, 2) == 2);
  CHECK(cpu.a() == 0x1A); // the pins, where the latch is high
  CHECK(run(cpu, 3) == 3);
  CHECK(cpu.pc() == 7);
  CHECK(cpu.reg(0) == 0);
}
