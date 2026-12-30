// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/tms9900/tms9900.h"

#include <catch2/catch_test_macros.hpp>

#include <array>

namespace {
struct Bus {
  std::array<std::uint16_t, 32768> words_{};
  std::array<bool, 4096> bits_{};
  int accesses_ = 0;
  std::uint16_t read(std::uint16_t address, bool) {
    ++accesses_;
    return words_[address / 2];
  }
  void write(std::uint16_t address, std::uint16_t value) {
    ++accesses_;
    words_[address / 2] = value;
  }
  bool cru_read(int bit) { return bits_[bit]; }
  void cru_write(int bit, bool value) { bits_[bit] = value; }
  void external(int) {}
};
using Processor = vitrine::devices::Tms9900<Bus>;

TEST_CASE("TMS9900 instruction clocks and memory cycles (TI table 3)", "[tms9900]") {
  Bus bus;
  Processor cpu(bus);
  auto& memory = bus.words_;
  cpu.workspace_pointer_ = 0x100;
  auto& first = memory[0x81];
  auto& second = memory[0x82];
  const auto run = [&](std::uint16_t instruction, int clocks, int accesses) {
    memory[cpu.program_counter_ / 2] = instruction;
    bus.accesses_ = 0;
    CHECK(cpu.step() == clocks);
    CHECK(bus.accesses_ == accesses);
  };
  SECTION("immediate and signed overflow") {
    memory[1] = 0x7fff;
    run(0x0201, 12, 3); // LI R1,>7FFF
    memory[3] = 1;
    run(0x0221, 14, 4); // AI R1,1
    CHECK(first == 0x8000);
    CHECK(cpu.status_ == 0x8800);
    run(0x0741, 14, 3); // ABS R1
    CHECK(cpu.status_ == 0x8800);
    run(0x0501, 12, 3); // NEG R1
    CHECK(first == 0x8000);
  }
  SECTION("MOVB *R1+,@>0200(R2) and compare") {
    first = 0x301;
    second = 2;
    memory[0x180] = 0x1234;
    memory[0x101] = 0xabcd;
    memory[1] = 0x200;
    run(0xd8b1, 28, 8);
    CHECK(memory[0x101] == 0x34cd);
    CHECK(first == 0x302);
    CHECK(cpu.status_ == 0xc400);
    run(0x8081, 14, 3); // C R1,R2
    run(0x1bfe, 10, 1); // JH -2
    CHECK(cpu.program_counter_ == 4);
    run(0x1301, 8, 1); // JEQ +1
  }
  SECTION("shifts with immediate and R0 counts") {
    first = 0x4001;
    run(0x0a21, 16, 3); // SLA R1,2
    CHECK(first == 4);
    CHECK(cpu.status_ == 0xd800);
    run(0x0b01, 52, 4); // SRC R1,0
    CHECK(first == 4);
  }
  SECTION("unsigned register pair") {
    first = 3;
    second = 0xffff;
    run(0x3881, 52, 5); // MPY R1,R2
    CHECK(second == 2);
    CHECK(memory[0x83] == 0xfffd);
    run(0x3c81, 124, 6); // DIV R1,R2
    CHECK(second == 0xffff);
    CHECK(memory[0x83] == 0);
    run(0x3c81, 16, 3);
    CHECK((cpu.status_ & Processor::kStatusOverflow) != 0);
  }
  SECTION("serial I/O and signed bit offsets") {
    memory[0x8c] = 0x20;
    first = 0x8500;
    run(0x3201, 36, 3); // LDCR R1,8
    CHECK(bus.bits_[23]);
    run(0x3602, 44, 4); // STCR R2,8
    CHECK(second == first);
    run(0x1dff, 12, 2); // SBO -1
    run(0x1fff, 12, 2); // TB -1
    CHECK((cpu.status_ & Processor::kStatusEqual) != 0);
    run(0x1eff, 12, 2);
    CHECK_FALSE(bus.bits_[15]);
  }
  SECTION("context switches and extended operations") {
    first = 0x200;
    second = 0x300;
    run(0x0401, 26, 6); // BLWP R1
    CHECK(cpu.program_counter_ == 0x300);
    run(0x0380, 14, 4); // RTWP
    CHECK(cpu.program_counter_ == 2);
    memory[0x20] = 0x400;
    run(0x2c01, 36, 8); // XOP R1,0
    CHECK(memory[0x20b] == 0x102);
    CHECK(cpu.status_ == Processor::kStatusXop);
  }
  SECTION("X uses extension word at caller PC") {
    first = 0x0202;
    memory[1] = 0x7654;
    run(0x0481, 16, 4);
    CHECK(second == 0x7654);
  }
  SECTION("format I word autoincrement followed by indirect byte arithmetic") {
    first = 0x301;
    second = 0x7faa;
    memory[0x180] = 0x1101;
    run(0xb091, 18, 5); // AB *R1,R2
    CHECK(second == 0x80aa);
    CHECK(cpu.status_ == 0x8c00); // unsigned positive, overflow and odd parity
    run(0x7091, 18, 5); // SB *R1,R2
    CHECK(second == 0x7faa);
    CHECK(cpu.status_ == 0xdc00);
    run(0xc0b1, 22, 6); // MOV *R1+,R2
    CHECK(second == 0x1101);
    CHECK(first == 0x303);
  }
  SECTION("format III bit comparisons change EQ alone") {
    first = 0x000f;
    second = 0xff0f;
    cpu.status_ = 0x1002;
    run(0x2081, 14, 3); // COC R1,R2
    CHECK(cpu.status_ == 0x3002);
    run(0x2481, 14, 3); // CZC R1,R2
    CHECK(cpu.status_ == 0x1002);
    run(0x2881, 14, 4); // XOR R1,R2
    CHECK(second == 0xff00);
    CHECK(cpu.status_ == 0x9002);
  }
  SECTION("format IV sixteen CRU bits wrapping the CRU address bus") {
    memory[0x8c] = 0x1ffe;
    first = 0x8003;
    run(0x3001, 52, 3); // LDCR R1,0
    CHECK(bus.bits_[4095]);
    CHECK(bus.bits_[0]);
    CHECK(bus.bits_[14]);
    run(0x3402, 60, 4); // STCR R2,0
    CHECK(second == first);
  }
  SECTION("symbolic branch and link saves the PC after its extension word") {
    memory[1] = 0x1200;
    run(0x06a0, 20, 4); // BL @>1200
    CHECK(cpu.program_counter_ == 0x1200);
    CHECK(memory[0x8b] == 4);
    run(0x045b, 12, 3); // B *R11
    CHECK(cpu.program_counter_ == 4);
  }
  SECTION("format VII idle and interrupt priority") {
    cpu.status_ = 3;
    memory[6] = 0x400;
    memory[7] = 0x500;
    run(0x0340, 12, 1); // IDLE
    CHECK(cpu.idle_);
    CHECK(cpu.step(4) == 2);
    CHECK(cpu.step(3) == 22);
    CHECK_FALSE(cpu.idle_);
    CHECK(cpu.status_ == 2);
    CHECK(cpu.program_counter_ == 0x500);
    run(0x0360, 12, 1); // RSET
    CHECK(cpu.status_ == 0);
  }
  SECTION("reset, LOAD and undefined instruction timing") {
    memory[0] = 0x200;
    memory[1] = 0x300;
    CHECK(cpu.reset() == 26);
    CHECK(bus.accesses_ == 5);
    run(0, 6, 1);
    memory[0x7ffe] = 0x400;
    memory[0x7fff] = 0x500;
    CHECK(cpu.step(-1) == 22);
    CHECK(memory[0x20d] == 0x200);
    CHECK(memory[0x20e] == 0x302);
  }
  SECTION("interrupt after LIMI and return") {
    memory[1] = 1;
    memory[2] = 0x200;
    memory[3] = 0x300;
    run(0x0300, 16, 2);
    bus.accesses_ = 0;
    CHECK(cpu.step(1) == 22);
    CHECK(bus.accesses_ == 5);
    CHECK(cpu.status_ == 0);
    run(0x0380, 14, 4);
    CHECK(cpu.status_ == 1);
    CHECK(cpu.program_counter_ == 4);
  }
}

TEST_CASE("TMS9900 reset loads its first vector and clears status", "[tms9900]") {
  Bus bus;
  Processor cpu(bus);
  bus.words_[0] = 0x1200;
  bus.words_[1] = 0x3400;
  cpu.status_ = 0xFFFF;
  cpu.workspace_pointer_ = 0x5678;
  cpu.program_counter_ = 0x9ABC;

  // Reset's context comes from vector 0: its workspace is even and starts at &1200.
  CHECK(cpu.reset() == 26);
  CHECK(cpu.workspace_pointer_ == 0x1200);
  CHECK(cpu.program_counter_ == 0x3400);
  CHECK(cpu.status_ == 0);
  CHECK_FALSE(cpu.idle_);
  CHECK(cpu.inhibit_);
}

TEST_CASE("TMS9900 compare keeps logical, signed, equal and parity results", "[tms9900]") {
  Bus bus;
  Processor cpu(bus);
  cpu.workspace_pointer_ = 0x100;
  bus.words_[0x81] = 0x8001;
  bus.words_[0x82] = 0x7FFF;

  // C R1,R2 compares 0x8001 with 0x7FFF as both unsigned and signed.
  // -32767 is signed less than 32767, while unsigned 0x8001 is greater.
  bus.words_[cpu.program_counter_ / 2] = 0x8081;
  CHECK(cpu.step() == 14);
  CHECK(cpu.status_ == Processor::kStatusLogicalGreater);

  bus.words_[0x81] = 0x0000;
  bus.words_[0x82] = 0x0000;
  bus.words_[cpu.program_counter_ / 2] = 0x8081;
  CHECK(cpu.step() == 14);
  CHECK(cpu.status_ == Processor::kStatusEqual);
}

TEST_CASE("TMS9900 arithmetic wraps and sets carry overflow and equal", "[tms9900]") {
  Bus bus;
  Processor cpu(bus);
  cpu.workspace_pointer_ = 0x100;
  bus.words_[0x81] = 0xFFFF;
  bus.words_[cpu.program_counter_ / 2] = 0x0221;
  bus.words_[1] = 0x0001;

  // 0xFFFF + 1 wraps to zero, so the equal and carry bits are set.
  CHECK(cpu.step() == 14);
  CHECK(bus.words_[0x81] == 0);
  CHECK(cpu.status_ == (Processor::kStatusCarry | Processor::kStatusEqual));

  bus.words_[0x81] = 0x8000;
  bus.words_[cpu.program_counter_ / 2] = 0x0501;
  CHECK(cpu.step() == 12);
  // NEG 0x8000 cannot be represented positively, so it remains 0x8000
  // and overflow is set.
  CHECK(bus.words_[0x81] == 0x8000);
  CHECK((cpu.status_ & Processor::kStatusOverflow) != 0);
}

TEST_CASE("TMS9900 branch opcodes follow each comparison status", "[tms9900]") {
  Bus bus;
  Processor cpu(bus);
  cpu.status_ = Processor::kStatusEqual;
  bus.words_[cpu.program_counter_ / 2] = 0x1301;

  // JEQ +1 from PC 0 advances across the extension direction to address 4.
  CHECK(cpu.step() == 10);
  CHECK(cpu.program_counter_ == 4);

  cpu.status_ = Processor::kStatusCarry;
  bus.words_[cpu.program_counter_ / 2] = 0x1801;
  CHECK(cpu.step() == 10);
  // JOC taken when carry is set: the fetch leaves PC at 6, then +2 is 8.
  CHECK(cpu.program_counter_ == 8);

  cpu.status_ = Processor::kStatusOverflow;
  bus.words_[cpu.program_counter_ / 2] = 0x1901;
  CHECK(cpu.step() == 8);
  // JNO is not taken while overflow is set.
  CHECK(cpu.program_counter_ == 10);
}

TEST_CASE("TMS9900 byte comparisons set odd parity from the low byte", "[tms9900]") {
  Bus bus;
  Processor cpu(bus);
  cpu.workspace_pointer_ = 0x100;
  bus.words_[0x81] = 0xABCD;
  bus.words_[0x82] = 0x0000;

  // CB R1,R2 compares register mode as a byte, selecting R1's high byte
  // 0xAB. Its five set bits give odd parity and no EQ result.
  bus.words_[cpu.program_counter_ / 2] = 0x9081;
  CHECK(cpu.step() == 14);
  CHECK((cpu.status_ & Processor::kStatusParity) != 0);
  CHECK((cpu.status_ & Processor::kStatusEqual) == 0);

  bus.words_[0x81] = 0xAC00;
  bus.words_[cpu.program_counter_ / 2] = 0x9081;
  CHECK(cpu.step() == 14);
  // 0xAC has four set bits, so parity is even.
  CHECK((cpu.status_ & Processor::kStatusParity) == 0);
}

TEST_CASE("TMS9900 listing consumes both extension words", "[tms9900]") {
  int length = 0;
  CHECK(Processor::disassemble(0, 0xc820, 0x1234, 0x5678, length) == "MOV @>1234,@>5678");
  CHECK(length == 6);
}
} // namespace
