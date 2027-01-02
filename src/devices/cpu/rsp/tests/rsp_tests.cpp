// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/rsp/rsp.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>

namespace vitrine::devices::rsp {
namespace {

struct Bus {
  std::array<std::uint32_t, 16> registers{};
  bool stopped = false;
  std::uint32_t rsp_read(unsigned index) { return registers[index]; }
  void rsp_write(unsigned index, std::uint32_t value) { registers[index] = value; }
  void rsp_break() { stopped = true; }
};

void instruction(Processor& cpu, unsigned pc, std::uint32_t value) {
  for (unsigned i = 0; i < 4; ++i) {
    cpu.write_byte(4096 + pc + i, static_cast<std::uint8_t>(value >> (24 - 8 * i)));
  }
}

} // namespace

TEST_CASE("RSP pairs independent units and keeps vector consumers behind pending writes", "[rsp]") {
  Processor cpu;
  Bus bus;
  instruction(cpu, 0, 0x24010002);  // addiu r1, r0, 2
  instruction(cpu, 4, 0x4a000090);  // vadd v2, v0, v0
  instruction(cpu, 8, 0x4a0210d0);  // vadd v3, v2, v2
  instruction(cpu, 12, 0x24210001); // addiu r1, r1, 1
  cpu.run(bus, 1);
  CHECK(cpu.state().pc == 8);
  CHECK(cpu.state().r[1] == 2);
  cpu.run(bus, 3);
  CHECK(cpu.state().pc == 8);
  cpu.run(bus, 1);
  CHECK(cpu.state().pc == 16);
  CHECK(cpu.state().r[1] == 3);
}

TEST_CASE("RSP single step waits for a scalar load and issues only one instruction", "[rsp]") {
  Processor cpu;
  Bus bus;
  cpu.write_byte(3, 18);
  instruction(cpu, 0, 0x8c010000);  // lw r1, 0(r0)
  instruction(cpu, 4, 0x24220001);  // addiu r2, r1, 1
  instruction(cpu, 8, 0x4a000090);  // vadd v2, v0, v0
  cpu.run(bus, 1);
  bool stepped = false;
  cpu.run(bus, 2, &stepped);
  CHECK_FALSE(stepped);
  CHECK(cpu.state().pc == 4);
  cpu.run(bus, 1, &stepped);
  CHECK(stepped);
  CHECK(cpu.state().pc == 8);
  CHECK(cpu.state().r[2] == 19);
}

TEST_CASE("RSP branch delays do not pair across the target", "[rsp]") {
  Processor cpu;
  Bus bus;
  instruction(cpu, 0, 0x10000003);  // beq r0, r0, 16
  instruction(cpu, 4, 0x24010001);
  instruction(cpu, 16, 0x4a000090);
  instruction(cpu, 20, 0x24020002);
  cpu.run(bus, 2);
  CHECK(cpu.state().pc == 16);
  CHECK(cpu.state().r[1] == 1);
  cpu.run(bus, 1);
  CHECK(cpu.state().pc == 16);
  cpu.run(bus, 1);
  CHECK(cpu.state().pc == 24);
  CHECK(cpu.state().r[2] == 2);
}

TEST_CASE("RSP jumps wrap, link before the delay slot and observe IMEM replacement", "[rsp]") {
  Processor cpu;
  Bus bus;
  instruction(cpu, 0xffc, 0x0c000003); // jal 12
  instruction(cpu, 0, 0x27e10001);     // addiu r1, r31, 1
  instruction(cpu, 4, 0x24010063);
  instruction(cpu, 12, 13);
  cpu.set_pc(0xfff);
  REQUIRE(cpu.run(bus, 1) == 1);
  CHECK(cpu.state().pc == 0);
  CHECK(cpu.state().r[31] == 4);
  CHECK(cpu.run(bus, 10) == 3); // delay slot, redirect, BREAK
  CHECK(bus.stopped);
  CHECK(cpu.state().r[1] == 5);
  CHECK(cpu.state().pc == 16);
  cpu.write_byte(0x1003, 9);
  cpu.set_pc(0);
  cpu.run(bus, 1);
  CHECK(cpu.state().r[1] == 13);
}

TEST_CASE("RSP misaligned scalar transfers wrap only within DMEM", "[rsp]") {
  Processor cpu;
  Bus bus;
  instruction(cpu, 0, 0x3c018123);  // lui
  instruction(cpu, 4, 0x3421abcd);  // ori
  instruction(cpu, 8, 0xac01ffff);  // sw -1
  instruction(cpu, 12, 0x8002ffff); // lb
  instruction(cpu, 16, 0x9003ffff); // lbu
  instruction(cpu, 20, 0x8404ffff); // lh
  instruction(cpu, 24, 0x9405ffff); // lhu
  instruction(cpu, 28, 0x8c06ffff); // lw
  instruction(cpu, 32, 0x2400ffff); // addiu r0
  cpu.run(bus, 9);
  CHECK(cpu.word(0xffc) == 0x81);
  CHECK(cpu.word(0) == 0x23abcd00);
  CHECK(cpu.word(4096) == 0x3c018123);
  const auto& r = cpu.state().r;
  CHECK(r[0] == 0);
  CHECK(r[2] == 0xffffff81);
  CHECK(r[3] == 0x81);
  CHECK(r[4] == 0xffff8123);
  CHECK(r[5] == 0x8123);
  CHECK(r[6] == 0x8123abcd);
}

TEST_CASE("RSP branches compare signed values and COP0 writes end the run", "[rsp]") {
  Processor cpu;
  Bus bus;
  instruction(cpu, 0, 0x2401ffff);  // addiu r1, r0, -1
  instruction(cpu, 4, 0x04200002);  // bltz r1, 16
  instruction(cpu, 8, 0x28220000);  // slti r2, r1, 0
  instruction(cpu, 12, 0x24020000);
  instruction(cpu, 16, 0x40824800); // mtc0 r2, 9
  instruction(cpu, 20, 0x40034800); // mfc0 r3, 9
  CHECK(cpu.run(bus, 12) == 5);
  CHECK(bus.registers[9] == 1);
  CHECK(cpu.state().pc == 20);
  cpu.run(bus, 1);
  CHECK(cpu.state().r[3] == 1);
}

TEST_CASE("RSP fractional multiplication saturates only the destination", "[rsp]") {
  Processor cpu;
  Bus bus;
  instruction(cpu, 0, 0x34018000);  // ori r1, r0, 0x8000
  instruction(cpu, 4, 0x48810800);  // mtc2 r1, v1[0]
  instruction(cpu, 8, 0x4b010080 | (1 << 11)); // vmulf v2, v1, v1[0]
  instruction(cpu, 12, 0x4b4000dd); // vsar v3, low
  instruction(cpu, 16, 0x4b20011d); // vsar v4, middle
  instruction(cpu, 20, 0x4b00015d); // vsar v5, high
  cpu.run(bus, 9); // MTC2 to VMULF adds three clocks
  const auto& s = cpu.state();
  CHECK(s.v[2][0] == 0x7fff);
  CHECK(s.v[2][1] == 0);
  CHECK(s.accumulator[0] == 0x80008000LL);
  CHECK(s.v[3][0] == 0x8000);
  CHECK(s.v[3][1] == 0x8000);
  CHECK(s.v[4][0] == 0x8000);
  CHECK(s.v[5][0] == 0);
}

TEST_CASE("RSP vector carry and borrow feed signed arithmetic", "[rsp]") {
  Processor cpu;
  Bus bus;
  instruction(cpu, 0, 0x2401ffff);
  instruction(cpu, 4, 0x48810800);
  instruction(cpu, 8, 0x4a010894);  // vaddc v2, v1, v1
  instruction(cpu, 12, 0x4a0000d0); // vadd v3, v0, v0
  instruction(cpu, 16, 0x4a010115); // vsubc v4, v0, v1
  instruction(cpu, 20, 0x4a000151); // vsub v5, v0, v0
  cpu.run(bus, 6);
  const auto& s = cpu.state();
  CHECK(s.vco == 1);
  CHECK(s.v[2][0] == 0xfffe);
  cpu.run(bus, 1);
  CHECK(s.v[3][0] == 1);
  CHECK(s.vco == 0);
  cpu.run(bus, 1);
  CHECK(s.vco == 0x101);
  CHECK(s.v[4][0] == 1);
  cpu.run(bus, 1);
  CHECK(s.v[5][0] == 0xffff);
  CHECK(s.vco == 0);
}

TEST_CASE("RSP quad and reverse quad loads join across each byte alignment", "[rsp]") {
  Processor cpu;
  Bus bus;
  for (unsigned j = 0; j < 32; ++j) {
    cpu.write_byte(j, static_cast<std::uint8_t>(j + 1));
  }
  for (unsigned start = 0; start < 16; ++start) {
    instruction(cpu, 0, 0x24010000 | start);
    instruction(cpu, 4, 0xc8212000);  // lqv v1, 0, 0(r1)
    instruction(cpu, 8, 0xc8212801);  // lrv v1, 0, 16(r1)
    instruction(cpu, 12, 0xe8012002); // sqv v1, 0, 32(r0)
    cpu.set_pc(0);
    cpu.run(bus, 7);
    for (unsigned j = 0; j < 16; ++j) {
      CHECK(cpu.state().data[32 + j] == start + j + 1);
    }
  }
}

TEST_CASE("RSP reciprocal high reads the preceding result and latches the next input", "[rsp]") {
  Processor cpu;
  Bus bus;
  instruction(cpu, 0, 0x4a000070);  // vrcp v1[0], v0[0]
  instruction(cpu, 4, 0x4a0008b2);  // vrcph v2[1], v0[0]
  instruction(cpu, 8, 0x24010001);
  instruction(cpu, 12, 0x48811800);
  instruction(cpu, 16, 0x4a030131); // vrcpl v4[0], v3[0]
  cpu.run(bus, 2);
  const auto& s = cpu.state();
  CHECK(s.v[1][0] == 0xffff);
  CHECK(s.v[2][1] == 0x7fff);
  CHECK(s.double_precision);
  cpu.run(bus, 5); // ADDIU paired with VRCPH, then MTC2, three stalls and VRCPL
  CHECK_FALSE(s.double_precision);
  CHECK(s.v[4][0] == 0xc000);
  CHECK(s.output == 0x7fff);
}

} // namespace vitrine::devices::rsp
