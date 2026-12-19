// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/arm/arm.h"

#include <catch2/catch_test_macros.hpp>

namespace {
using namespace vitrine::devices;

struct Bus {
  std::array<std::uint32_t, 256> words{};
  std::string trace;
  std::uint32_t fault = ~0u;
  bool translated = false;
  int waits = -1;
  std::uint32_t coprocessor_data = 0;

  void idle(ArmCycle cycle) { trace += "NSIC"[static_cast<unsigned>(cycle)]; }
  void fast() { trace += 'F'; }

  ArmRead read(ArmCycle cycle, std::uint32_t address, bool byte, bool user, bool fetch) {
    idle(cycle);
    if (!fetch) {
      translated = user;
    }
    const auto word = words[(address >> 2) & 255];
    return {byte ? (word >> (8 * (address & 3))) & 255 : word, address == fault};
  }

  bool write(ArmCycle cycle, std::uint32_t address, std::uint32_t value, bool byte, bool user) {
    idle(cycle);
    translated = user;
    if (address == fault) {
      return true;
    }
    auto& word = words[(address >> 2) & 255];
    const auto shift = 8 * (address & 3);
    word = byte ? (word & ~(255u << shift)) | (value << shift) : value;
    return false;
  }

  int coprocessor(std::uint32_t instruction, std::uint32_t& value) {
    if ((instruction & (1 << 20)) != 0) {
      value = coprocessor_data;
    } else {
      coprocessor_data = value;
    }
    return waits;
  }

  bool coprocessor_word(std::uint32_t value) {
    coprocessor_data = value;
    return false;
  }
};

struct Machine {
  Bus bus;
  Arm<Bus> cpu{bus};

  void start(std::uint32_t instruction, std::uint32_t next = 0xe1a00000) {
    bus.words[0] = instruction;
    bus.words[1] = next;
    cpu.reset();
    CHECK(bus.trace == "NS");
    bus.trace.clear();
  }
};

TEST_CASE_METHOD(Machine, "ARM2 fetch queue and conditional branch with link", "[arm]") {
  start(0x0b000002, 0xebfffffd); // BLEQ skipped, BL back to zero
  bus.words[1] = 0;
  cpu.step();
  CHECK(bus.trace == "S");
  cpu.step();
  CHECK(bus.trace == "SSNS");
  CHECK(cpu.pc() == 0);
  CHECK(cpu.reg(14) == 0x0c00000b);
}

TEST_CASE_METHOD(Machine, "ARM2 R15 on both ALU buses, VLSI p. 2-35", "[arm]") {
  start(0xe28f0000, 0xe1a0121f); // ADD R0,PC,#0 then MOV R1,PC,LSL R2
  cpu.step();
  CHECK(cpu.reg(0) == 8);
  cpu.step();
  CHECK(cpu.reg(1) == 0x0c000013);
  CHECK(bus.trace == "SSI");
}

TEST_CASE_METHOD(Machine, "ARM2 arithmetic flags and conditional execution", "[arm]") {
  start(0xe2910001, 0xe2d02000); // ADDS, SBCS
  cpu.reg(1) = 0x7fffffff;
  cpu.step();
  CHECK((cpu.psr() & cpu.kFlags) == 0x90000000);
  CHECK(cpu.condition(10));
  CHECK_FALSE(cpu.condition(11));
  cpu.step();
  CHECK(cpu.reg(2) == 0x7fffffff);
  CHECK((cpu.psr() & cpu.kFlags) == 0x30000000);
}

TEST_CASE_METHOD(Machine, "ARM2 rotated immediate sets carry, unrotated preserves it", "[arm]") {
  start(0xe3b00102, 0xe3300000); // MOVS #&80000000 then TEQ #0
  cpu.step();
  CHECK(cpu.reg(0) == 0x80000000);
  cpu.step();
  CHECK((cpu.psr() & cpu.kFlags) == 0xa0000000);
}

TEST_CASE("ARM2 barrel shifter at zero and word boundaries", "[arm]") {
  const auto shift = ArmRegisters::shift;
  CHECK(shift(1, 0, 32, true, false).carry);
  CHECK_FALSE(shift(1, 0, 33, true, true).carry);
  CHECK(shift(0x80000000, 1, 0, false, false).carry);
  CHECK(shift(0x80000000, 1, 0, true, false).value == 0x80000000);
  CHECK(shift(0x80000000, 2, 255, true, false).value == 0xffffffff);
  CHECK(shift(0x80000000, 2, 0, false, false).carry);
  CHECK(shift(3, 3, 0, false, true).value == 0x80000001);
  CHECK(shift(0x80000000, 3, 32, true, false).carry);
  CHECK(shift(2, 3, 33, true, false).value == 1);
}

TEST_CASE_METHOD(Machine, "ARM2 Booth iterations, table 21", "[arm]") {
  start(0xe0000291, 0xe0303291); // MUL, MLAS
  cpu.reg(1) = 7;
  cpu.reg(2) = 8;
  cpu.step();
  CHECK(cpu.reg(0) == 56);
  CHECK(bus.trace == "SIII");
  bus.trace.clear();
  cpu.reg(2) = 0xffffffff;
  cpu.reg(3) = 7;
  cpu.step();
  CHECK(cpu.reg(0) == 0);
  CHECK(cpu.condition(0));
  CHECK(bus.trace == "S" + std::string(16, 'I'));
}

TEST_CASE_METHOD(Machine, "ARM2 unaligned word and translated byte store", "[arm]") {
  start(0xe5910001, 0xe4e10004);
  cpu.reg(1) = 128;
  bus.words[32] = 0x11223344;
  cpu.step();
  CHECK(cpu.reg(0) == 0x44112233);
  CHECK(bus.trace == "SNI");
  cpu.step();
  CHECK(bus.words[32] == 0x11223333);
  CHECK(bus.translated);
  CHECK(cpu.reg(1) == 132);
  cpu.step();
  CHECK(bus.trace == "SNISNN");
}

TEST_CASE_METHOD(Machine, "ARM2 STM and LDM base order and PC restore", "[arm]") {
  start(0xe9218003, 0xe8f18003); // STMDB R1!,{R0,R1,PC} and LDMIA R1!,{R0,R1,PC}^
  cpu.reg(1) = 128;
  cpu.step();
  CHECK(bus.words[30] == 116);
  CHECK(bus.words[31] == 0x0c00000f);
  CHECK(bus.trace == "SNSS");
  bus.words[31] = 0xa0000040;
  cpu.step();
  CHECK(cpu.reg(1) == 116);
  CHECK(cpu.reg(15) == 0xa0000040);
  CHECK(bus.trace == "SNSSNNSSINS");
}

TEST_CASE_METHOD(Machine, "ARM2 TEQP, FIQ priority and banked return", "[arm]") {
  bus.words[7] = 0xe25ef004; // SUBS PC,R14,#4
  start(0xe33ff000);         // TEQP PC,#0
  cpu.reg(13) = 11;
  cpu.step();
  CHECK(cpu.mode() == ArmMode::User);
  cpu.reg(8) = 17;
  cpu.step(true, true);
  CHECK(cpu.pc() == 28);
  CHECK(cpu.reg(8) == 0);
  CHECK(cpu.reg(14) == 8);
  cpu.step();
  CHECK(cpu.reg(8) == 17);
  CHECK(cpu.pc() == 4);
  cpu.step(true);
  CHECK(cpu.mode() == ArmMode::Irq);
  CHECK(cpu.reg(13) == 0);
  CHECK(cpu.reg(13, ArmMode::Supervisor) == 11);
}

TEST_CASE_METHOD(Machine, "ARM2 fault vectors and restart addresses", "[arm]") {
  SECTION("SWI") {
    start(0xef000011);
    cpu.step();
    CHECK(cpu.pc() == 8);
    CHECK(bus.trace == "SNS");
  }
  SECTION("absent coprocessor") {
    start(0xee100110);
    cpu.step();
    CHECK(cpu.pc() == 4);
    CHECK(bus.trace == "SINS");
  }
  SECTION("prefetch") {
    bus.fault = 0;
    start(0xe3a00001);
    cpu.step();
    CHECK(cpu.pc() == 12);
    CHECK(cpu.reg(0) == 0);
  }
  SECTION("address") {
    start(0xe4810004);
    cpu.reg(1) = 0x04000000;
    cpu.step();
    CHECK(cpu.pc() == 20);
    CHECK(cpu.reg(1) == 0x04000000);
    CHECK(bus.words[0] == 0xe4810004);
    CHECK(cpu.reg(14) == 0x0c00000b);
    return;
  }
  SECTION("data") {
    bus.fault = 128;
    start(0xe4910004);
    cpu.reg(1) = 128;
    cpu.step();
    CHECK(cpu.pc() == 16);
    CHECK(cpu.reg(1) == 128);
    CHECK(cpu.reg(14) == 0x0c00000b);
    return;
  }
  CHECK(cpu.reg(14) == 0x0c000007);
}

TEST_CASE_METHOD(Machine, "ARM2 LDM abort restores updated base and finishes bus burst", "[arm]") {
  start(0xe8b1000f);
  cpu.reg(1) = 128;
  cpu.reg(3) = 7;
  bus.fault = 136;
  cpu.step();
  CHECK(cpu.pc() == 16);
  CHECK(cpu.reg(1) == 144);
  CHECK(cpu.reg(3) == 7);
  CHECK(bus.trace == "SNSSSINS");
}

TEST_CASE_METHOD(Machine, "ARM2 coprocessor register, data and memory operations", "[arm]") {
  start(0xee000110, 0xee101110);
  bus.words[2] = 0xee000100;
  bus.words[3] = 0xed920101;
  bus.waits = 1;
  cpu.reg(0) = 42;
  cpu.reg(2) = 128;
  bus.words[33] = 43;
  cpu.step();
  cpu.step();
  CHECK(cpu.reg(1) == 42);
  CHECK(bus.trace == "SICSICI");
  cpu.step();
  cpu.step();
  CHECK(bus.trace == "SICSICISISIN");
  CHECK(bus.coprocessor_data == 43);
}

TEST_CASE("ARM2 data processing opcode table", "[arm]") {
  // R1 = 6, R2 = 3, C clear. The four comparison instructions preserve R0.
  constexpr std::uint32_t kResults[] = {2,  5,  3,  0xfffffffdu, 9, 9, 2, 0xfffffffcu,
                                        42, 42, 42, 42,          7, 3, 4, 0xfffffffcu};
  for (unsigned opcode = 0; opcode < 16; ++opcode) {
    CAPTURE(opcode);
    Machine machine;
    machine.start(0xe0110002 | (opcode << 21));
    machine.cpu.reg(0) = 42;
    machine.cpu.reg(1) = 6;
    machine.cpu.reg(2) = 3;
    machine.cpu.step();
    CHECK(machine.cpu.reg(0) == kResults[opcode]);
    CHECK(machine.bus.trace == "S");
  }
}

TEST_CASE_METHOD(Machine, "ARM2 discarded abort and user status protection", "[arm]") {
  bus.fault = 4;
  bus.words[2] = 0xe33ff000; // TEQP PC,#0
  bus.words[3] = 0xe33ff103; // TEQP PC,#&C0000000
  bus.words[4] = 0xe33ff003; // TEQP PC,#3
  start(0xea000000);
  cpu.step();
  CHECK(cpu.pc() == 8);
  cpu.step();
  CHECK(cpu.mode() == ArmMode::User);
  cpu.step();
  CHECK(cpu.psr() == 0xc0000000);
  cpu.step();
  CHECK(cpu.mode() == ArmMode::User);
}

TEST_CASE("ARM swap is available only on the later processors", "[arm]") {
  for (auto model : {ArmModel::Arm2, ArmModel::Arm3, ArmModel::Arm250}) {
    Bus bus;
    Arm<Bus> cpu(bus, model);
    bus.words[0] = 0xe1010092; // SWP R0,R2,[R1]
    bus.words[32] = 123;
    cpu.reset();
    cpu.reg(1) = 128;
    cpu.reg(2) = 456;
    cpu.step();
    if (model == ArmModel::Arm2) {
      CHECK(cpu.reg(14) == 0x0c000007);
      CHECK(bus.words[32] == 123);
    } else {
      CHECK(bus.words[32] == 456);
      CHECK(cpu.reg(0) == 123);
      CHECK(bus.trace == "NSSNNI");
    }
  }
}

TEST_CASE_METHOD(Machine, "ARM2 user-bank LDM advances the supervisor stack", "[arm]") {
  start(0xe8fd7fff, 0xe1a00000);
  bus.words[2] = 0xe8fd8000;
  cpu.reg(13) = 128;
  bus.words[32 + 13] = 256;
  bus.words[32 + 15] = 0x40000040;
  cpu.step();
  CHECK(cpu.reg(13) == 188);
  CHECK(cpu.reg(13, ArmMode::User) == 256);
  cpu.step();
  cpu.step();
  CHECK(cpu.reg(15) == 0x40000040);
  CHECK(cpu.reg(13) == 256);
  CHECK(cpu.reg(13, ArmMode::Supervisor) == 192);
}

TEST_CASE("ARM2 disassembly", "[arm]") {
  CHECK(arm_disassemble(0, 0xe33ff000) == "TEQP PC, #&0");
  CHECK(arm_disassemble(4, 0xebfffffd) == "BL &0000000");
  CHECK(arm_disassemble(0, 0xe9218003) == "STMDB R1!, {R0, R1, PC}");
  CHECK(arm_disassemble(0, 0xe5910001) == "LDR R0, [R1, #1]");
  CHECK(arm_disassemble(0, 0xe1a00061) == "MOV R0, R1, RRX");
}
TEST_CASE("ARM3 CP15 identification and privilege", "[arm]") {
  Bus bus;
  Arm cpu(bus, ArmModel::Arm3);
  bus.words[0] = 0xee100f10; // MRC p15,0,r0,c0,c0
  cpu.reset();
  cpu.step();
  CHECK(cpu.reg(0) == 0x41560300);
  cpu.reg(15) = 0;
  cpu.jump(0);
  cpu.step();
  CHECK(cpu.mode() == ArmMode::Supervisor);
  CHECK(cpu.pc() == 4);
  CHECK(cpu.reg(14) == 4);
}

TEST_CASE("ARM3 instruction and data cache share four-word fills", "[arm]") {
  Bus bus;
  Arm cpu(bus, ArmModel::Arm3);
  bus.words[0] = 0xee030f10; // cacheable
  bus.words[1] = 0xee040f10; // updateable
  bus.words[2] = 0xee020f10; // enable
  bus.words[3] = 0xe5912004; // LDR r2,[r1,#4]
  bus.words[4] = 0xe5c13005; // STRB r3,[r1,#5]
  bus.words[5] = 0xe5914004; // LDR r4,[r1,#4]
  bus.words[6] = 0xe1015093; // SWP r5,r3,[r1]
  bus.words[33] = 0x12345678;
  cpu.reset();
  cpu.reg(0) = 1;
  cpu.reg(1) = 128;
  cpu.reg(3) = 0xab;
  cpu.step();
  cpu.step();
  cpu.step();
  bus.trace.clear();
  SECTION("abort at the start of the line") {
    bus.fault = 128;
    cpu.step();
    CHECK(cpu.pc() == 16);
    CHECK(cpu.reg(2) == 0);
    CHECK(bus.trace == "NSSSNFFF");
    return;
  }
  cpu.step();
  CHECK(bus.trace == "NSSSNSSSF");
  CHECK(cpu.reg(2) == 0x12345678);
  bus.trace.clear();
  cpu.step();
  CHECK(bus.words[33] == 0x1234ab78);
  bus.words[33] = 0;
  cpu.step();
  CHECK(cpu.reg(4) == 0x1234ab78);
  CHECK(bus.trace == "FNFFF");
  bus.words[32] = 42;
  cpu.step();
  CHECK(cpu.reg(5) == 42);
  CHECK(bus.words[32] == 0xab);
}

TEST_CASE("ARM3 cache maintenance while disabled", "[arm]") {
  ArmCache cache;
  std::uint32_t value = 2;
  REQUIRE(cache.transfer(0xee020f10, value));
  value = 1;
  REQUIRE(cache.transfer(0xee040f10, value));
  cache.install(0, false, {});
  CHECK(cache.find(0, true) == nullptr);
  cache.written(0, 42, false, true);
  REQUIRE(cache.find(0, false) != nullptr);
  CHECK((*cache.find(0, false))[0] == 42);
  value = 1u << 31;
  REQUIRE(cache.transfer(0xee050f10, value));
  cache.written(0x03ffffff, 0, false, false);
  CHECK(cache.find(0, false) == nullptr);
  cache.install(0, true, {});
  CHECK(cache.find(0, false) != nullptr);
  REQUIRE(cache.transfer(0xee010f10, value));
  CHECK(cache.find(0, true) == nullptr);
}
} // namespace
