// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/tms9900/tms9995.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <string>
#include <vector>

namespace {

struct Bus {
  std::array<std::uint8_t, 0x10000> memory{};
  std::map<int, bool> bits;
  std::vector<std::uint16_t> accesses;

  std::uint8_t read(std::uint16_t address) {
    accesses.push_back(address);
    return memory[address];
  }
  void write(std::uint16_t address, std::uint8_t value) {
    accesses.push_back(address);
    memory[address] = value;
  }
  bool cru_read(int bit) { return bits[bit]; }
  void cru_write(int bit, bool level) { bits[bit] = level; }
  void external(int) {}
};

constexpr std::uint16_t kWorkspace = 0xF000;
constexpr std::uint16_t kProgram = 0x0100;

struct Bench {
  Bus bus;
  vitrine::devices::Tms9995<Bus> cpu{bus};

  Bench() {
    cpu.workspace_pointer_ = kWorkspace;
    cpu.program_counter_ = kProgram;
  }
  void word(std::uint16_t address, std::uint16_t value) {
    bus.memory[address] = static_cast<std::uint8_t>(value >> 8);
    bus.memory[address + 1u] = static_cast<std::uint8_t>(value & 0xFF);
  }
  void reg(int number, std::uint16_t value) {
    const auto address = static_cast<std::uint16_t>(cpu.workspace_pointer_ + number * 2);
    cpu.poke_on_chip(address, static_cast<std::uint8_t>(value >> 8));
    cpu.poke_on_chip(static_cast<std::uint16_t>(address + 1), static_cast<std::uint8_t>(value & 0xFF));
  }
  [[nodiscard]] int reg(int number) const {
    const auto address = static_cast<std::uint16_t>(cpu.workspace_pointer_ + number * 2);
    return (cpu.peek_on_chip(address) << 8) | cpu.peek_on_chip(static_cast<std::uint16_t>(address + 1));
  }
  // Runs one instruction from outside memory, and returns its cycles without the second one its fetch took: TI's
  // tables are for a program in memory a word wide.
  int run(std::initializer_list<std::uint16_t> words) {
    std::uint16_t at = cpu.program_counter_;
    int extra = 0;
    for (const std::uint16_t value : words) {
      word(at, value);
      at = static_cast<std::uint16_t>(at + 2);
      ++extra;
    }
    bus.accesses.clear();
    return cpu.step() - extra;
  }
};

} // namespace

TEST_CASE("TMS9995: the cycles of TI's table", "[tms9995]") {
  Bench bench;
  bench.reg(1, 0x1234);
  bench.reg(2, 0x0004);
  CHECK(bench.run({0xA081}) == 4);         // A R1,R2
  CHECK(bench.reg(2) == 0x1238);
  CHECK(bench.run({0xC081}) == 3);         // MOV R1,R2
  CHECK(bench.run({0x8081}) == 4);         // C R1,R2
  CHECK(bench.run({0x0203, 0x5678}) == 3); // LI R3
  CHECK(bench.run({0x0223, 0x0001}) == 4); // AI R3
  CHECK(bench.reg(3) == 0x5679);
  CHECK(bench.run({0x06C3}) == 13); // SWPB R3
  CHECK(bench.reg(3) == 0x7956);
  CHECK(bench.run({0x04C3}) == 3);  // CLR R3
  CHECK(bench.run({0x0583}) == 3);  // INC R3
  CHECK(bench.run({0x0A43}) == 9);  // SLA R3,4
  CHECK(bench.reg(3) == 0x0010);
  CHECK(bench.run({0x1000}) == 3); // JMP to the next
  CHECK(bench.run({0x3881}) == 23); // MPY R1,R2
  CHECK(bench.run({0x1D00}) == 8); // SBO 0
  CHECK(bench.run({0x0300, 0x0002}) == 5); // LIMI 2
  CHECK((bench.cpu.status_ & 15) == 2);
}

TEST_CASE("TMS9995: a byte instruction touches only its byte, and MOV doesn't read its target", "[tms9995]") {
  Bench bench;
  bench.reg(1, 0xE000);
  bench.reg(2, 0xAB00);
  bench.run({0xD442}); // MOVB R2,*R1
  CHECK(bench.bus.accesses == std::vector<std::uint16_t>{0x100, 0x101, 0xE000});
  CHECK(bench.bus.memory[0xE000] == 0xAB);
  bench.reg(1, 0x2001);
  bench.bus.memory[0x2001] = 0x5A;
  bench.run({0xD0D1}); // MOVB *R1,R3
  CHECK(bench.reg(3) == 0x5A00);
  bench.reg(1, 0x2000);
  bench.run({0xC442}); // MOV R2,*R1
  CHECK(bench.bus.accesses == std::vector<std::uint16_t>{0x104, 0x105, 0x2000, 0x2001});
}

TEST_CASE("TMS9995: its own four instructions", "[tms9995]") {
  Bench bench;
  bench.reg(0, 0xFFFE); // -2
  bench.reg(1, 0x0003);
  bench.run({0x01C1}); // MPYS R1
  CHECK(bench.reg(0) == 0xFFFF);
  CHECK(bench.reg(1) == 0xFFFA);
  bench.reg(2, 0x0004);
  bench.run({0x0182}); // DIVS R2: -6 / 4
  CHECK(bench.reg(0) == 0xFFFF);
  CHECK(bench.reg(1) == 0xFFFE);
  bench.reg(2, 0);
  bench.run({0x0182});
  CHECK((bench.cpu.status_ & 0x0800) != 0);
  bench.reg(3, 0x8003);
  bench.run({0x0083}); // LST R3
  CHECK(bench.cpu.status_ == 0x8003);
  bench.reg(4, 0xF021);
  bench.run({0x0094}); // LWP R4
  CHECK(bench.cpu.workspace_pointer_ == 0xF020);

  int length = 0;
  using State = vitrine::devices::Tms9995State;
  CHECK(State::disassemble(0, 0x0083, 0, 0, length) == "LST R3");
  CHECK(State::disassemble(0, 0x01E0, 0x1234, 0, length) == "MPYS @>1234");
  CHECK(length == 4);
  CHECK(State::disassemble(0, 0x0203, 0x1234, 0, length) == "LI R3,>1234");
}

TEST_CASE("TMS9995: the decrementer interrupts, and starts again", "[tms9995]") {
  Bench bench;
  bench.word(0x000C, 0xF020); // level 3
  bench.word(0x000E, 0x0200);
  bench.reg(12, 0x1EE0);
  bench.run({0x1D01});         // SBO 1: on
  bench.run({0x0300, 0x0003}); // LIMI 3
  bench.cpu.poke_on_chip(0xFFFA, 0);
  bench.cpu.poke_on_chip(0xFFFB, 10);
  int cycles = 0;
  while (bench.cpu.workspace_pointer_ == kWorkspace && cycles < 1000) {
    bench.word(bench.cpu.program_counter_, 0x1000);
    cycles += bench.cpu.step();
  }
  CHECK(cycles >= 40);
  CHECK(cycles < 70);
  CHECK(bench.cpu.program_counter_ == 0x0200);
  CHECK((bench.cpu.status_ & 15) == 2);
  CHECK(bench.cpu.peek_on_chip(0xFFFB) > 0);
}

TEST_CASE("TMS9995: interrupt 4 is a level, and an instruction that isn't one is level 2", "[tms9995]") {
  Bench bench;
  bench.word(0x0010, 0xF020);
  bench.word(0x0012, 0x0200);
  bench.word(0x0008, 0xF040);
  bench.word(0x000A, 0x0300);
  bench.cpu.set_interrupt4(true);
  bench.run({0x1000}); // masked
  CHECK(bench.cpu.workspace_pointer_ == kWorkspace);
  bench.run({0x0300, 0x0004});
  const std::uint16_t back = bench.cpu.program_counter_;
  bench.cpu.step();
  CHECK(bench.cpu.program_counter_ == 0x0200);
  CHECK(bench.reg(14) == back);
  bench.cpu.set_interrupt4(false);
  bench.run({0x0380}); // RTWP
  CHECK(bench.cpu.program_counter_ == back);
  bench.run({0x1000});
  CHECK(bench.cpu.workspace_pointer_ == kWorkspace);

  bench.run({0x0000});
  CHECK(bench.cpu.program_counter_ == 0x0300);
  CHECK((bench.cpu.status_ & 15) == 1);
}

TEST_CASE("TMS9995: its CRU space is eight times the TMS9900's", "[tms9995]") {
  Bench bench;
  bench.reg(12, 0xEC00);
  bench.bus.bits[0x7603] = true;
  bench.run({0x1F03}); // TB 3
  CHECK((bench.cpu.status_ & 0x2000) != 0);
  bench.run({0x3602}); // STCR R2,8
  CHECK(bench.reg(2) >> 8 == 0x08);
}

TEST_CASE("TMS9995: the link can hold an access", "[tms9995]") {
  Bench bench;
  const int free = bench.run({0x0200, 0x1234}); // LI R0
  bench.cpu.stall(0);
  CHECK(bench.cpu.elapsed() == free + 2);
  struct SlowBus : Bus {
    vitrine::devices::Tms9995<SlowBus>* cpu = nullptr;
    std::uint8_t read(std::uint16_t address) {
      cpu->stall(3);
      return Bus::read(address);
    }
  };
  SlowBus slow;
  vitrine::devices::Tms9995<SlowBus> cpu{slow};
  slow.cpu = &cpu;
  cpu.workspace_pointer_ = kWorkspace;
  cpu.program_counter_ = kProgram;
  slow.memory[kProgram] = 0x02;
  slow.memory[kProgram + 2] = 0x12;
  slow.memory[kProgram + 3] = 0x34;
  CHECK(cpu.step() == free + 2 + 4 * 3); // four bytes
}

TEST_CASE("TMS9995 on-chip memory and decrementer use different byte halves", "[tms9995]") {
  Bench bench;
  bench.cpu.poke_on_chip(0xF000, 0xA5);
  bench.cpu.poke_on_chip(0xF001, 0x3C);
  CHECK(bench.cpu.peek_on_chip(0xF000) == 0xA5);
  bench.cpu.poke_on_chip(0xFFFA, 0x12);
  bench.cpu.poke_on_chip(0xFFFB, 0x34);
  CHECK(bench.cpu.peek_on_chip(0xFFFA) == 0x12);
  CHECK(bench.cpu.peek_on_chip(0xFFFB) == 0x34);

  bench.cpu.poke_on_chip(0xFFFA, 0xAB);
  CHECK(bench.cpu.peek_on_chip(0xFFFA) == 0xAB);
  CHECK(bench.cpu.peek_on_chip(0xFFFB) == 0x34);
}

TEST_CASE("TMS9995 signed multiplication records sign and zero", "[tms9995]") {
  Bench bench;
  bench.reg(0, 0x8000);
  bench.reg(1, 0x8000);
  bench.run({0x01C1}); // MPYS R1

  // -32768 * -32768 = 1073741824, which is 0x40000000.
  CHECK(bench.reg(0) == 0x4000);
  CHECK(bench.reg(1) == 0x0000);
  CHECK((bench.cpu.status_ & 0x0800) == 0);
  CHECK((bench.cpu.status_ & 0x4000) != 0);

  bench.reg(0, 0x0000);
  bench.reg(1, 0x0000);
  bench.run({0x01C1}); // MPYS R1
  CHECK(bench.reg(0) == 0);
  CHECK(bench.reg(1) == 0);
  CHECK((bench.cpu.status_ & 0x2000) != 0);
}

TEST_CASE("TMS9995 signed division keeps quotient and remainder", "[tms9995]") {
  Bench bench;
  bench.reg(0, 0xFFFF);
  bench.reg(1, 0x8000);
  bench.reg(2, 0x0001);
  bench.run({0x0182}); // DIVS R2

  // -32768 / 1 is -32768 with remainder zero.
  CHECK(bench.reg(0) == 0x8000);
  CHECK(bench.reg(1) == 0);
  CHECK((bench.cpu.status_ & 0x0800) == 0);
  CHECK((bench.cpu.status_ & 0x4000) == 0);

  bench.reg(0, 0xFFFF);
  bench.reg(1, 0x8000);
  bench.reg(2, 0);
  bench.run({0x0182});
  // A zero divisor has no result and sets overflow.
  CHECK(bench.reg(0) == 0xFFFF);
  CHECK(bench.reg(1) == 0x8000);
  CHECK((bench.cpu.status_ & 0x0800) != 0);
}

TEST_CASE("TMS9995 interrupt one latches and interrupt four acknowledges edges", "[tms9995]") {
  Bench bench;
  bench.word(0x0004, 0xF020);
  bench.word(0x0006, 0x0200);
  bench.word(0x0010, 0xF020);
  bench.word(0x0012, 0x0300);
  bench.run({0x0300, 0x0004});

  bench.cpu.set_interrupt1(true);
  bench.run({0x1000});
  CHECK(bench.cpu.program_counter_ == 0x0200);
  bench.cpu.set_interrupt1(false);

  bench.run({0x0380});
  bench.run({0x0300, 0x0004});
  bench.cpu.set_interrupt4(true);
  bench.run({0x1000});
  CHECK(bench.cpu.program_counter_ == 0x0300);
  bench.cpu.set_interrupt4(false);
}

TEST_CASE("TMS9995 invalid instructions switch to vector eight", "[tms9995]") {
  Bench bench;
  bench.word(0x0008, 0xF020);
  bench.word(0x000A, 0x0400);
  bench.run({0x0000});

  CHECK(bench.cpu.program_counter_ == 0x0400);
  CHECK(bench.cpu.workspace_pointer_ == 0xF020);
  CHECK((bench.cpu.status_ & 15) == 1);
  bench.reg(12, 0x1FDA);
  bench.run({0x1F00}); // TB the invalid-instruction flag
  CHECK((bench.cpu.status_ & 0x2000) != 0);
}

TEST_CASE("TMS9995 savestate resumes the decrementer mid-operation", "[tms9995]") {
  Bench first;
  first.word(0x000C, 0xF020);
  first.word(0x000E, 0x0200);
  first.reg(12, 0x1EE0);
  first.run({0x1D01});         // SBO 1: decrementer on
  first.run({0x0300, 0x0003}); // LIMI 3
  first.cpu.poke_on_chip(0xFFFA, 0);
  first.cpu.poke_on_chip(0xFFFB, 6);
  first.run({0x1000});
  first.run({0x1000});

  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  first.cpu.sync_state(writer);

  Bench second;
  second.bus.memory = first.bus.memory;
  auto reader = vitrine::emu::StateArchive::reader(saved);
  second.cpu.sync_state(reader);
  reader.finish();

  for (int step = 0; step < 8; ++step) {
    first.run({0x1000});
    second.run({0x1000});
    CHECK(first.cpu.program_counter_ == second.cpu.program_counter_);
    CHECK(first.cpu.workspace_pointer_ == second.cpu.workspace_pointer_);
    CHECK(first.cpu.status_ == second.cpu.status_);
    CHECK(first.cpu.peek_on_chip(0xFFFA) == second.cpu.peek_on_chip(0xFFFA));
    CHECK(first.cpu.peek_on_chip(0xFFFB) == second.cpu.peek_on_chip(0xFFFB));
  }
}
