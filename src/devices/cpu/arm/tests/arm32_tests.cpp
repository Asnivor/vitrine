// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/arm/arm32.h"

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <initializer_list>
#include <span>
#include <vector>

namespace {
using namespace vitrine;
using namespace vitrine::devices;

constexpr std::uint32_t kDevice = 0x03000000;
constexpr std::uint32_t kRam = 0x10000000;
constexpr int kFirst = 100;
constexpr int kNext = 40;

struct Memory {
  std::uint8_t* bytes;
  bool writable;
  std::int32_t first;
  std::int32_t next;
};

// 64 KB of memory at 0, 1 MB at kRam, and a device.
struct Board {
  std::vector<std::uint8_t> low = std::vector<std::uint8_t>(0x10000);
  std::vector<std::uint8_t> ram = std::vector<std::uint8_t>(0x100000);
  std::uint32_t device = 0x11223344;
  std::uint32_t written = 0;

  Memory memory(std::uint32_t physical) {
    if (physical >= kRam) {
      return {&ram[physical & 0xFF000], true, kFirst, kNext};
    }
    if (physical >= kDevice) {
      return {nullptr, true, kFirst, kNext};
    }
    return {&low[physical & 0xF000], true, kFirst, kNext};
  }
  std::uint32_t read_device(std::uint32_t, bool) { return device; }
  void write_device(std::uint32_t, std::uint32_t value, bool) { written = value; }

  void put(std::uint32_t address, std::uint32_t word) {
    std::memcpy(memory(address).bytes + (address & 0xFFF), &word, 4);
  }
  std::uint32_t get(std::uint32_t address) {
    std::uint32_t word = 0;
    std::memcpy(&word, memory(address).bytes + (address & 0xFFF), 4);
    return word;
  }
};

struct Machine {
  Board board;
  Arm32<Board> cpu{board, kArm610, 1};

  void load(std::uint32_t address, std::initializer_list<std::uint32_t> words) {
    for (const std::uint32_t word : words) {
      board.put(address, word);
      address += 4;
    }
  }
  void step(int count = 1) {
    for (int i = 0; i < count; ++i) {
      cpu.run(cpu.time() + 1);
    }
  }
  // Into Supervisor32 with 32-bit programs and data, by a program at 0.
  void start_32_bit() {
    load(0, {0xE3A00030,   // MOV R0, #&30
             0xEE010F10,   // MCR P15, 0, R0, C1, C0
             0xE3A000D3,   // MOV R0, #&D3
             0xE129F000}); // MSR CPSR, R0
    cpu.reset();
    step(4);
    REQUIRE(cpu.cpsr() == 0xD3);
  }
};

} // namespace

TEST_CASE_METHOD(Machine, "ARM32 starts as a 26-bit processor", "[arm32]") {
  load(0, {0xE1A0100F,         // MOV R1, PC
           0xEB000001,         // BL &10
           0, 0, 0xE33FF102}); // TEQP PC, #&80000000
  cpu.reset();
  step(2);
  CHECK(cpu.reg(1) == 0x0C00000B); // PC with I, F and the supervisor's mode
  CHECK(cpu.reg(14) == 0x0C00000B);
  step();
  CHECK(cpu.cpsr() == 0x80000000); // User26, interrupts on
  CHECK(cpu.user());
}

TEST_CASE_METHOD(Machine, "ARM32 enters exceptions in their own modes and returns", "[arm32]") {
  start_32_bit();
  load(4, {0xE1B0F00E});    // MOVS PC, R14
  load(0x10, {0xE3A0D055,   // MOV R13, #&55
              0xE7F000F0,   // undefined
              0xE1A0200D}); // MOV R2, R13
  step(2);
  CHECK(cpu.cpsr() == 0xDB);
  CHECK(cpu.spsr() == 0xD3);
  CHECK(cpu.reg(14) == 0x18);
  CHECK(cpu.reg(13) != 0x55);
  CHECK(cpu.pc() == 4);
  step(2);
  CHECK(cpu.cpsr() == 0xD3);
  CHECK(cpu.reg(2) == 0x55);
}

TEST_CASE_METHOD(Machine, "ARM32 takes interrupts between instructions", "[arm32]") {
  start_32_bit();
  load(0x10, {0xE321F013,      // MSR CPSR_ctl, #&13
              0xE3A01001,      // MOV R1, #1
              0xE3A01002});    // MOV R1, #2
  board.put(0x18, 0xE25EF004); // SUBS PC, R14, #4: this address is also the program's third instruction
  cpu.set_interrupts(true, false);
  step(2);
  CHECK(cpu.pc() == 0x18);
  CHECK(cpu.cpsr() == 0x92);
  CHECK(cpu.reg(14) == 0x18);
  CHECK(cpu.spsr() == 0x13);
  step();
  CHECK(cpu.pc() == 0x14);
  CHECK(cpu.cpsr() == 0x13);
}

TEST_CASE_METHOD(Machine, "ARM32 loads and stores words, bytes and blocks", "[arm32]") {
  start_32_bit();
  board.put(kRam, 0x44332211);
  load(0x10, {0xE3A00201,   // MOV R0, #&10000000
              0xE5901001,   // LDR R1, [R0, #1]
              0xE5D02003,   // LDRB R2, [R0, #3]
              0xE5C02005,   // STRB R2, [R0, #5]
              0xE5A02008,   // STR R2, [R0, #8]!
              0xE8A00007,   // STMIA R0!, {R0, R1, R2}
              0xE9300018}); // LDMDB R0!, {R3, R4}
  step(7);
  CHECK(cpu.reg(1) == 0x11443322);
  CHECK(cpu.reg(2) == 0x44);
  CHECK(board.get(kRam + 4) == 0x4400);
  CHECK(board.get(kRam + 8) == kRam + 8); // the base went out before it changed
  CHECK(board.get(kRam + 12) == 0x11443322);
  CHECK(cpu.reg(0) == kRam + 12);
  CHECK(cpu.reg(3) == 0x11443322);
  CHECK(cpu.reg(4) == 0x44);
}

TEST_CASE_METHOD(Machine, "ARM32 puts device bytes on every lane and takes them from their own", "[arm32]") {
  start_32_bit();
  load(0x10, {0xE3A00403,   // MOV R0, #&03000000
              0xE5D01002,   // LDRB R1, [R0, #2]
              0xE5C01000}); // STRB R1, [R0]
  step(3);
  CHECK(cpu.reg(1) == 0x22);
  CHECK(board.written == 0x22222222);
}

namespace {

// Page tables at kRam + 0x4000: the first megabyte flat, a section at 0x20000000 for the RAM, and small pages from
// 0x30000000.
struct Mapped : Machine {
  static constexpr std::uint32_t kTable = kRam + 0x4000;
  static constexpr std::uint32_t kSmall = kRam + 0x8000;

  void map(std::uint32_t control) {
    board.put(kTable, 0x00000C02);               // everyone may read and write it
    board.put(kTable + 0x200 * 4, kRam | 0xC0E); // cacheable and bufferable
    board.put(kTable + 0x300 * 4, kSmall | 0x01);
    board.put(kSmall, (kRam + 0x2000) | 0x55E); // privileged only
    board.put(kSmall + 4, (kRam + 0x3000) | 0xFFE);
    start_32_bit();
    load(0x10, {0xEE020F10,   // MCR P15, 0, R0, C2, C0
                0xEE031F10,   // MCR P15, 0, R1, C3, C0
                0xEE012F10,   // MCR P15, 0, R2, C1, C0
                0xE1A00000,   // MOV R0, R0
                0xE1A00000}); // MOV R0, R0
    cpu.set_register(0, kTable);
    cpu.set_register(1, 1); // domain 0 is a client
    cpu.set_register(2, control);
    step(5);
    REQUIRE(cpu.pc() == 0x24);
  }
};

} // namespace

TEST_CASE_METHOD(Mapped, "ARM32 translates sections and pages", "[arm32]") {
  map(0x31);
  board.put(kRam + 0x3004, 0x12345678);
  load(0x24, {0xE5901000,   // LDR R1, [R0]
              0xE5921000}); // LDR R1, [R2]
  cpu.set_register(0, 0x20003004);
  cpu.set_register(2, 0x30001004);
  step();
  CHECK(cpu.reg(1) == 0x12345678);
  cpu.set_register(1, 0);
  step();
  CHECK(cpu.reg(1) == 0x12345678);
  CHECK(cpu.physical(0x30001004) == kRam + 0x3004);
  CHECK_FALSE(cpu.physical(0x40000000).has_value());
}

TEST_CASE_METHOD(Mapped, "ARM32 reports what an abort was for", "[arm32]") {
  map(0x71);                // late aborts
  load(0x24, {0xE4901004,   // LDR R1, [R0], #4
              0xE4A01004,   // STRT R1, [R0], #4
              0xEE153F10,   // MRC P15, 0, R3, C5, C0
              0xEE164F10}); // MRC P15, 0, R4, C6, C0
  SECTION("no entry in the first table") {
    cpu.set_register(0, 0x40000000);
    step();
    CHECK(cpu.pc() == 0x10);
    CHECK(cpu.cpsr() == 0xD7);
    CHECK(cpu.reg(14) == 0x2C);
    CHECK(cpu.reg(0) == 0x40000004);
    cpu.set_register(15, 0x2C);
    step(2);
    CHECK((cpu.reg(3) & 0xF) == 5);
    CHECK(cpu.reg(4) == 0x40000000);
  }
  SECTION("no entry in the second") {
    cpu.set_register(0, 0x30002000);
    step();
    cpu.set_register(15, 0x2C);
    step(2);
    CHECK((cpu.reg(3) & 0xF) == 7);
  }
  SECTION("a page that isn't for user programs") {
    cpu.set_register(0, 0x30000000);
    step();
    CHECK(cpu.pc() == 0x28);
    step();
    CHECK(cpu.pc() == 0x10);
    cpu.set_register(15, 0x2C);
    step(2);
    CHECK((cpu.reg(3) & 0xF) == 15);
  }
}

TEST_CASE_METHOD(Mapped, "ARM32 keeps the 26-bit modes off the vectors", "[arm32]") {
  map(0x31);
  load(0x24, {0xE3A00003,   // MOV R0, #3
              0xE129F000,   // MSR CPSR, R0
              0xE3A01000,   // MOV R1, #0
              0xE5912000,   // LDR R2, [R1]
              0xE5812000}); // STR R2, [R1]
  step(4);
  CHECK(cpu.cpsr() == 3);
  CHECK(cpu.reg(2) == 0xE3A00030);
  step();
  CHECK(cpu.pc() == 0x10);
  CHECK(cpu.cpsr() == 0x97);
  CHECK(cpu.spsr() == 3);
}

TEST_CASE_METHOD(Mapped, "ARM32's cache and write buffer save time", "[arm32]") {
  map(0x3D);
  load(0x24, {0xE5901000,   // LDR R1, [R0]
              0xE5901004,   // LDR R1, [R0, #4]
              0xE5801008,   // STR R1, [R0, #8]
              0xE5801008,   // STR R1, [R0, #8]
              0xE5801008,   // STR R1, [R0, #8]
              0xE5801008,   // STR R1, [R0, #8]
              0xE5801008}); // STR R1, [R0, #8]
  cpu.set_register(0, 0x20003000);
  step(); // the program's section is not cacheable, so each instruction has a fetch of kNext or kFirst
  const auto after_miss = cpu.time();
  step();
  CHECK(cpu.time() - after_miss < kFirst + 10);
  // Uncached fetches wait for the buffer, which shows that the writes are still going on after the instruction.
  const auto before = cpu.time();
  step();
  CHECK(cpu.time() - before <= kFirst + 2);
  step();
  CHECK(cpu.time() - before >= 2 * kFirst);
}

TEST_CASE_METHOD(Mapped, "ARM32 state goes on where it was", "[arm32]") {
  map(0x3D);
  load(0x24, {0xE2811001,   // ADD R1, R1, #1
              0xE5801000,   // STR R1, [R0]
              0xE5902000,   // LDR R2, [R0]
              0xEAFFFFFB}); // B &24
  cpu.set_register(0, 0x20003000);
  step(41);
  std::vector<std::byte> saved;
  auto writer = emu::StateArchive::writer(saved);
  cpu.sync_state(writer);
  const auto ram = board.ram;
  step(100);
  const auto time = cpu.time();
  const auto count = cpu.reg(1);
  board.ram = ram;
  auto reader = emu::StateArchive::reader(saved);
  cpu.sync_state(reader);
  step(100);
  CHECK(cpu.time() == time);
  CHECK(cpu.reg(1) == count);
}

TEST_CASE("ARM32 disassembly has the status registers", "[arm32]") {
  CHECK(arm32_disassemble(0, 0xE10F0000) == "MRS R0, CPSR");
  CHECK(arm32_disassemble(0, 0xE169F001) == "MSR SPSR, R1");
  CHECK(arm32_disassemble(0, 0xE321F013) == "MSR CPSR_ctl, #&13");
  CHECK(arm32_disassemble(0x10000000, 0xEAFFFFFE) == "B &10000000");
  CHECK(arm32_disassemble(0, 0xE1A00061) == "MOV R0, R1, RRX");
}

namespace {

// The 3DO's: a device at kDevice that refuses an access when it is told to.
struct BigEndianBoard : Board {
  Arm32<BigEndianBoard>* cpu = nullptr;
  bool refuses = false;

  std::uint32_t read_device(std::uint32_t, bool) {
    if (refuses) {
      cpu->refuse_access();
    }
    return device;
  }
};

struct Arm60 {
  BigEndianBoard board;
  Arm32<BigEndianBoard> cpu{board, kArm60BigEndian, 1};

  void run(std::initializer_list<std::uint32_t> words) {
    std::uint32_t address = 0;
    for (const std::uint32_t word : words) {
      board.put(address, word);
      address += 4;
    }
    board.cpu = &cpu;
    cpu.reset();
    for (std::size_t i = 0; i < words.size(); ++i) {
      cpu.run(cpu.time() + 1);
    }
  }
};

} // namespace

TEST_CASE_METHOD(Arm60, "ARM60 starts in a 32-bit mode and has no coprocessor 15", "[arm32]") {
  run({0xEE110F10}); // MRC P15, 0, R0, C1, C0
  CHECK(cpu.cpsr() == 0xDB);
  CHECK(cpu.pc() == 4);
}

TEST_CASE_METHOD(Arm60, "ARM60: a word's first byte is its top one", "[arm32]") {
  board.put(0x100, 0x11223344);
  run({0xE3A00C01,   // MOV R0, #&100
       0xE5D01000,   // LDRB R1, [R0]
       0xE5D02003,   // LDRB R2, [R0, #3]
       0xE5903002,   // LDR R3, [R0, #2]
       0xE5C02004,   // STRB R2, [R0, #4]
       0xE3A04403,   // MOV R4, #&03000000
       0xE5D45001}); // LDRB R5, [R4, #1]
  CHECK(cpu.reg(1) == 0x11);
  CHECK(cpu.reg(2) == 0x44);
  CHECK(cpu.reg(3) == 0x33441122);
  CHECK(board.get(0x104) == 0x44000000);
  CHECK(cpu.reg(5) == 0x22);
}

TEST_CASE_METHOD(Arm60, "ARM60: an access that the board refuses is a data abort", "[arm32]") {
  board.refuses = true;
  run({0xE3A04403,   // MOV R4, #&03000000
       0xE5945000}); // LDR R5, [R4]
  CHECK(cpu.pc() == 0x10);
  CHECK((cpu.cpsr() & 0x1F) == 0x17);
  CHECK(cpu.reg(14) == 0x0C);
  CHECK(cpu.reg(5) == 0);
}
