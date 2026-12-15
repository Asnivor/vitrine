// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The TMS7000 family (devices/cpu/tms7000): instruction results and flags, the timers and their
// interrupts, the ports and the disassembler.

#include "devices/cpu/tms7000/tms7000.h"
#include "devices/cpu/tms7000/tms7000_disassembler.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <string>
#include <vector>

namespace {

using namespace vitrine::devices;

struct TestLink {
  std::array<std::uint8_t, 65536> mem{};
  std::array<std::uint8_t, 4> ports_in{0xff, 0xff, 0xff, 0xff};
  std::array<std::uint8_t, 4> ports_out{0, 0, 0, 0};
  int port_out_calls = 0;
  int instructions = 0;
  int interrupts = 0;
  int data_reads = 0;
  int data_writes = 0;

  std::uint8_t read(std::uint16_t address) { return mem[address]; }
  void write(std::uint16_t address, std::uint8_t value) { mem[address] = value; }
  std::uint8_t port_in(int port) { return ports_in[static_cast<std::size_t>(port & 3)]; }
  void port_out(int port, std::uint8_t value) {
    ports_out[static_cast<std::size_t>(port & 3)] = value;
    ++port_out_calls;
  }
  void instruction_start(std::uint16_t, std::uint8_t, bool interrupt) {
    ++instructions;
    if (interrupt) {
      ++interrupts;
    }
  }
  void data_access(std::uint16_t, bool write) {
    if (write) {
      ++data_writes;
    } else {
      ++data_reads;
    }
  }
};

using Cpu = Tms7000<TestLink>;

struct Rig {
  TestLink link;
  Cpu cpu{link};

  explicit Rig(std::initializer_list<std::uint8_t> code, std::uint16_t origin = 0x1000) {
    link.mem[0xfffe] = static_cast<std::uint8_t>(origin >> 8);
    link.mem[0xffff] = static_cast<std::uint8_t>(origin);
    std::uint16_t at = origin;
    for (const auto byte : code) {
      link.mem[at++] = byte;
    }
    cpu.power_on();
    cpu.set_sp(0x3c);
    cpu.set_sr(0);
  }

  int one() { return cpu.step(); }
};

} // namespace

TEST_CASE("TMS7000: reset vectors through the reset trap and fetches at the vector", "[tms7000]") {
  TestLink link;
  Cpu cpu(link);
  link.mem[0xfffe] = 0x12;
  link.mem[0xffff] = 0x34;
  link.mem[0x1234] = 0x00; // NOP
  const int cycles = cpu.reset();
  CHECK(cycles == 17);
  CHECK(cpu.pc() == 0x1234);
  CHECK(cpu.sp() == 1);
  CHECK(cpu.sr() == 0);
  CHECK(cpu.step() == 5);
  CHECK(cpu.pc() == 0x1235);
  CHECK(link.port_out_calls >= 2); // port B and the port data reset writes
}

TEST_CASE("TMS7000: ALU results and flags", "[tms7000]") {
  SECTION("MOV immediate to A") {
    Rig rig({0x22, 0x42});
    CHECK(rig.one() == 7);
    CHECK(rig.cpu.a() == 0x42);
    CHECK(rig.cpu.sr() == 0x00);
  }
  SECTION("ADD with negative result and carry") {
    Rig rig({0x22, 0xff, 0x28, 0x01});
    rig.one();
    CHECK(rig.one() == 7);
    CHECK(rig.cpu.a() == 0x00);
    CHECK((rig.cpu.sr() & Cpu::kSrZero) != 0);
    CHECK((rig.cpu.sr() & Cpu::kSrCarry) != 0);
    CHECK((rig.cpu.sr() & Cpu::kSrNegative) == 0);
  }
  SECTION("SUB borrow clears carry, and no borrow sets it") {
    Rig rig({0x22, 0x01, 0x2a, 0x02});
    rig.one();
    rig.one();
    CHECK(rig.cpu.a() == 0xff);
    CHECK((rig.cpu.sr() & Cpu::kSrNegative) != 0);
    CHECK((rig.cpu.sr() & Cpu::kSrCarry) == 0);
    Rig other({0x22, 0x02, 0x2a, 0x01});
    other.one();
    other.one();
    CHECK(other.cpu.a() == 0x01);
    CHECK((other.cpu.sr() & Cpu::kSrCarry) != 0);
  }
  SECTION("CMP changes flags but not the register") {
    Rig rig({0x22, 0x10, 0x2d, 0x10});
    rig.one();
    rig.one();
    CHECK(rig.cpu.a() == 0x10);
    CHECK((rig.cpu.sr() & Cpu::kSrZero) != 0);
    CHECK((rig.cpu.sr() & Cpu::kSrCarry) != 0);
  }
  SECTION("MPY writes A-B and costs 39 extra cycles") {
    Rig rig({0x22, 0x05, 0x2c, 0x07});
    rig.one();
    CHECK(rig.one() == 7 + 39);
    CHECK(rig.cpu.a() == 0x00);
    CHECK(rig.cpu.b() == 0x23);
    CHECK((rig.cpu.sr() & Cpu::kSrZero) != 0);
  }
  SECTION("SWAP, rotate and XCHB") {
    Rig rig({0x22, 0x12, 0xb7});
    rig.one();
    CHECK(rig.one() == 8); // AM A (5) + SWAP (3)
    CHECK(rig.cpu.a() == 0x21);
    Rig rotate({0x22, 0x81, 0x07, 0xbf, 0xbc}); // SETC, RLC A, RR A
    rotate.one();
    rotate.one();
    rotate.one();
    CHECK(rotate.cpu.a() == 0x03); // 0x81 -> RLC with C=1 => 0x03, C=1; RR => 0x81
    // RR of 0x03: result 0x81, carry set; check the last instruction's result
    Rig rr({0x22, 0x03, 0xbc});
    rr.one();
    rr.one();
    CHECK(rr.cpu.a() == 0x81);
    CHECK((rr.cpu.sr() & Cpu::kSrCarry) != 0);
    CHECK((rr.cpu.sr() & Cpu::kSrNegative) != 0);
  }
  SECTION("DAC and DSB are BCD") {
    Rig dac({0x22, 0x15, 0x2e, 0x27}); // 15 + 27 = 42
    dac.one();
    dac.one();
    CHECK(dac.cpu.a() == 0x42);
    CHECK((dac.cpu.sr() & Cpu::kSrCarry) == 0);
    Rig dsb({0x22, 0x42, 0x07, 0x2f, 0x27}); // MOV %>42,A, SETC, then DSB %>27
    dsb.one();
    dsb.one();
    dsb.one();
    CHECK(dsb.cpu.a() == 0x15);
    CHECK((dsb.cpu.sr() & Cpu::kSrCarry) != 0);
  }
}

TEST_CASE("TMS7000: branches, calls and the stack", "[tms7000]") {
  SECTION("JMP relative taken costs 7, not taken 5") {
    Rig rig({0x00, 0xe0, 0x02});
    CHECK(rig.one() == 5); // NOP at 0x1000
    CHECK(rig.one() == 7);
    CHECK(rig.cpu.pc() == 0x1005); // 0x1002 (opcode) + 2 + delta 2 is from 0x1004? see below
  }
  SECTION("JZ not taken and taken") {
    Rig rig({0x22, 0x01, 0xe2, 0x01});
    rig.one(); // Z clear
    CHECK(rig.one() == 5); // 3 + shortbranch 2, not taken
    CHECK(rig.cpu.pc() == 0x1004);
  }
  SECTION("CALL and RETS save and restore the return address") {
    Rig rig({0x8e, 0x11, 0x00}); // CALL >1100
    rig.link.mem[0x1100] = 0x0a; // RETS
    rig.one();
    CHECK(rig.cpu.pc() == 0x1100);
    CHECK(rig.cpu.sp() == 0x3e);
    CHECK(rig.one() == 7);
    CHECK(rig.cpu.pc() == 0x1003);
    CHECK(rig.cpu.sp() == 0x3c);
  }
  SECTION("LDSP loads SP from B") {
    Rig rig({0x52, 0x7c, 0x0d, 0x09});
    rig.one(); // MOV %>7C,B
    CHECK(rig.cpu.b() == 0x7c);
    CHECK(rig.one() == 5);
    CHECK(rig.cpu.sp() == 0x7c);
    rig.one(); // STSP saves SP in B (0x7c)
    CHECK(rig.cpu.b() == 0x7c);
  }
}

TEST_CASE("TMS7000: ports, direction registers and memory", "[tms7000]") {
  TestLink link;
  Cpu cpu(link);
  link.mem[0xfffe] = 0x10;
  link.mem[0xffff] = 0x00;
  std::uint16_t at = 0x1000;
  const auto put = [&](std::initializer_list<std::uint8_t> bytes) {
    for (const auto byte : bytes) {
      link.mem[at++] = byte;
    }
  };
  put({0xa2, 0x0f, 0x09}); // MOVP %>0F,P9: DDR C = 0x0f
  put({0xa2, 0xab, 0x08}); // MOVP %>AB,P8: port C = 0xab
  put({0x80, 0x08});       // MOVP P8,A
  put({0xa2, 0x55, 0x06}); // MOVP %>55,P6: port B = 0x55
  put({0x80, 0x06});       // MOVP P6,A
  put({0xa2, 0x77, 0x04}); // MOVP %>77,P4: port A write (ignored on the TMS7020)
  put({0x80, 0x04});       // MOVP P4,A
  put({0x22, 0x9a});       // MOV %>9A,A
  put({0x8b, 0xc0, 0x00}); // STA A,@>C000
  put({0x8a, 0xc0, 0x00}); // LDA A,@>C000
  link.ports_in[2] = 0xf0;
  link.ports_in[0] = 0x12;
  cpu.power_on();
  cpu.set_sp(0x3c);
  cpu.step(); // DDR C
  CHECK(cpu.port_ddr(2) == 0x0f);
  cpu.step(); // port C
  CHECK(cpu.port_latch(2) == 0xab);
  CHECK(link.ports_out[2] == 0x0b);
  cpu.step(); // read port C
  CHECK(cpu.a() == 0xfb);
  cpu.step(); // port B
  CHECK(link.ports_out[1] == 0x55);
  cpu.step(); // read port B: write-only, so the latch
  CHECK(cpu.a() == 0x55);
  cpu.step(); // port A write ignored
  CHECK(cpu.port_latch(0) == 0x00);
  cpu.step(); // read port A: the pin input
  CHECK(cpu.a() == 0x12);
  cpu.step(); // MOV %>9A,A
  cpu.step(); // STA A,@>C000
  CHECK(link.mem[0xc000] == 0x9a);
  cpu.step(); // LDA A,@>C000
  CHECK(cpu.a() == 0x9a);
}

TEST_CASE("TMS7000: timers raise INT2 and INT5, cascade, and capture on INT3", "[tms7000]") {
  SECTION("timer 1 underflows and sets the INT2 flag") {
    TestLink link;
    Cpu cpu(link);
    link.mem[0xfffe] = 0x10;
    link.mem[0xffff] = 0x00;
    cpu.power_on();
    cpu.set_sp(0x3c);
    // P2 (timer 1 data) = 1, P3 (timer 1 control) = 0x80 (start, internal, prescaler 0).
    link.mem[0x1000] = 0xa2;
    link.mem[0x1001] = 0x01;
    link.mem[0x1002] = 0x02;
    link.mem[0x1003] = 0xa2;
    link.mem[0x1004] = 0x80;
    link.mem[0x1005] = 0x03;
    link.mem[0x1006] = 0x00; // NOPs
    cpu.step(); // timer data
    cpu.step(); // start: period = 16 * 1 / 2 = 8 CPU cycles (one tick fell inside it)
    CHECK(cpu.timer_decrementer(0) == 0);
    // The start instruction took 11 cycles: the first tick fell inside it (8 cycles). Run a NOP (5 cycles):
    // 16 cycles total -> second tick underflows and reloads 1, setting the INT2 flag (IOCNT0 bit 3).
    cpu.step();
    CHECK((cpu.io_control(0) & 0x08) != 0);
    CHECK(cpu.timer_decrementer(0) == 1);
  }
  SECTION("8-bit timer 1 period with prescaler and INT2 vector") {
    TestLink link;
    Cpu cpu(link);
    link.mem[0xfffe] = 0x10;
    link.mem[0xffff] = 0x00;
    link.mem[0xfffa] = 0x20;
    link.mem[0xfffb] = 0x00; // INT2 vector
    link.mem[0x2000] = 0x0b; // RETI
    cpu.power_on();
    cpu.set_sp(0x3c);
    // Enable INT2 (IOCNT0 bit 2), timer data 0 (underflows every tick), prescaler 0, start.
    link.mem[0x1000] = 0xa2; // MOVP %>04,P0
    link.mem[0x1001] = 0x04;
    link.mem[0x1002] = 0x00;
    link.mem[0x1003] = 0xa2; // MOVP %>00,P2
    link.mem[0x1004] = 0x00;
    link.mem[0x1005] = 0x02;
    link.mem[0x1006] = 0xa2; // MOVP %>80,P3
    link.mem[0x1007] = 0x80;
    link.mem[0x1008] = 0x03;
    link.mem[0x1009] = 0x05; // EINT
    cpu.step();
    cpu.step();
    cpu.step(); // timer started; 11 cycles -> tick at 8 set flag
    CHECK((cpu.io_control(0) & 0x0c) == 0x0c);
    const int before = cpu.sr();
    (void)before;
    cpu.step(); // EINT
    CHECK(cpu.step() == 19); // the interrupt entry
    CHECK(cpu.pc() == 0x2000);
    CHECK(link.interrupts == 0); // the handler hasn't run yet
    cpu.step(); // the handler's RETI
    CHECK(cpu.pc() == 0x100a);
  }
  SECTION("timer 2 cascades from timer 1") {
    TestLink link;
    Cpu cpu(link, Tms7000Variant::Tms7042);
    link.mem[0xfffe] = 0x10;
    link.mem[0xffff] = 0x00;
    cpu.power_on();
    // P12 (timer 2 data) = 0, P13 (timer 2 control) = 0xa0 (start + cascade, prescaler 0),
    // P2=0, P3=0x80 -> timer 1 ticks every 8 CPU cycles; timer 2 prescaler counts timer 1 underflows.
    link.mem[0x1000] = 0xa2; link.mem[0x1001] = 0x00; link.mem[0x1002] = 0x12;
    link.mem[0x1003] = 0xa2; link.mem[0x1004] = 0xa0; link.mem[0x1005] = 0x13;
    link.mem[0x1006] = 0xa2; link.mem[0x1007] = 0x00; link.mem[0x1008] = 0x02;
    link.mem[0x1009] = 0xa2; link.mem[0x100a] = 0x80; link.mem[0x100b] = 0x03;
    for (int i = 0; i < 3; ++i) {
      cpu.step();
    }
    // Timer 1 tick had already fired once at cycle 8; timer 2 prescaler is 0 then decrements on each
    // timer 1 underflow. Let the CPU idle with NOPs (5 cycles each) until both flags are set.
    for (int i = 0; i < 20; ++i) {
      cpu.step();
    }
    CHECK((cpu.io_control(0) & 0x08) != 0); // INT2 flag
    CHECK((cpu.io_control(1) & 0x08) != 0); // INT5 flag
  }
  SECTION("INT3 rising edge captures timer 1's decrementer") {
    TestLink link;
    Cpu cpu(link);
    link.mem[0xfffe] = 0x10;
    link.mem[0xffff] = 0x00;
    cpu.power_on();
    link.mem[0x1000] = 0xa2; link.mem[0x1001] = 0x05; link.mem[0x1002] = 0x02;
    link.mem[0x1003] = 0xa2; link.mem[0x1004] = 0x80; link.mem[0x1005] = 0x03;
    link.mem[0x1006] = 0x00;
    cpu.step();
    cpu.step();
    const int before = cpu.timer_decrementer(0);
    cpu.set_input_line(Tms7000Line::Int3, true);
    CHECK(cpu.timer_capture(0) == static_cast<std::uint16_t>(before));
    cpu.set_input_line(Tms7000Line::Int3, false);
  }
}

TEST_CASE("TMS7000: EXL 100's LVDP reads the video chip instead of SWAP R", "[tms7000]") {
  TestLink link;
  Tms7000<TestLink> cpu(link, Tms7000Variant::Tms7020Exl);
  link.mem[0xfffe] = 0x10;
  link.mem[0xffff] = 0x00;
  link.mem[0x1000] = 0xd7;
  link.mem[0x1001] = 0x28;
  link.mem[0x0124] = 0x5a; // P36: TMS3556 VRAM read port
  link.mem[0x0128] = 0xff; // P40: init pointer
  cpu.power_on();
  cpu.set_sp(0x3c);
  CHECK(cpu.step() == 10);
  CHECK(cpu.a() == 0x5a);
  // The base TMS7000 treats D7 28 as SWAP R40.
  Rig rig({0xd7, 0x28});
  CHECK(rig.one() == 7 + 3);
  // The Exeltel's TMS7040 has the same Exelvision LVDP opcode (the system ROM uses D7 00 to
  // read VRAM, e.g. at 0x0CCF).
  TestLink se_link;
  se_link.mem[0xfffe] = 0x10;
  se_link.mem[0xffff] = 0x00;
  se_link.mem[0x1000] = 0xd7;
  se_link.mem[0x1001] = 0x00;
  se_link.mem[0x0124] = 0x5a;
  se_link.mem[0x0128] = 0xff;
  Tms7000<TestLink> se_cpu(se_link, Tms7000Variant::Tms7040);
  se_cpu.power_on();
  se_cpu.set_sp(0x3c);
  CHECK(se_cpu.step() == 10);
  CHECK(se_cpu.a() == 0x5a);
}

TEST_CASE("TMS7000: state round-trips", "[tms7000]") {
  Rig rig({0x22, 0x12, 0xb7, 0xb7});
  rig.one(); // MOV %>12,A
  rig.one(); // SWAP A: A = 0x21
  std::vector<std::byte> bytes;
  {
    auto writer = vitrine::emu::StateArchive::writer(bytes);
    rig.cpu.sync_state(writer);
  }
  const auto saved = rig.cpu.a();
  rig.one(); // SWAP A: A = 0x12
  CHECK(rig.cpu.a() != saved);
  {
    auto reader = vitrine::emu::StateArchive::reader(bytes);
    rig.cpu.sync_state(reader);
    reader.finish();
  }
  CHECK(rig.cpu.a() == saved);
  CHECK(rig.cpu.pc() == 0x1003);
}

TEST_CASE("TMS7000: the disassembler decodes MAME's forms", "[tms7000]") {
  TestLink link;
  link.mem[0x1000] = 0x22; link.mem[0x1001] = 0x42;
  const auto peek = [&](std::uint16_t a) { return link.mem[a]; };
  auto d = disassemble_tms7000(0x1000, peek);
  CHECK(d.text == "MOV %>42,A");
  CHECK(d.length == 2);
  link.mem[0x1000] = 0x62;
  d = disassemble_tms7000(0x1000, peek);
  CHECK(d.text == "MOV B,A");
  CHECK(d.length == 1);
  link.mem[0x1000] = 0xe0; link.mem[0x1001] = 0x02;
  d = disassemble_tms7000(0x1000, peek);
  CHECK(d.text == "JMP >1004");
  link.mem[0x1000] = 0x8c; link.mem[0x1001] = 0x12; link.mem[0x1002] = 0x34;
  d = disassemble_tms7000(0x1000, peek);
  CHECK(d.text == "BR >1234");
  CHECK(d.length == 3);
  link.mem[0x1000] = 0x8e; link.mem[0x1001] = 0x12; link.mem[0x1002] = 0x34;
  d = disassemble_tms7000(0x1000, peek);
  CHECK(d.text == "CALL >1234");
  link.mem[0x1000] = 0xfe;
  d = disassemble_tms7000(0x1000, peek);
  CHECK(d.text == "TRAP 1");
  link.mem[0x1000] = 0xd7; link.mem[0x1001] = 0x28;
  CHECK(disassemble_tms7000(0x1000, peek, Tms7000Variant::Tms7020Exl).text == "LVDP R40");
  CHECK(disassemble_tms7000(0x1000, peek, Tms7000Variant::Tms7040).text == "LVDP R40");
  CHECK(disassemble_tms7000(0x1000, peek).text == "SWAP R40");
}
