// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// What sets the 80186 apart from the 8086 before it and the 80286 after it. No suite of recordings exists for it; the
// 80286's (i80286_sst_tests.cpp) goes through the same instructions.

#include "devices/cpu/i80186/i80186.h"
#include "devices/cpu/i80286/i80286.h"
#include "devices/cpu/x86/tests/flat_bench.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <initializer_list>

namespace {

using vitrine::devices::X86Model;

template <X86Model kModel>
class RealBench : public vitrine::x86_tests::FlatBench<kModel> {
public:
  RealBench() {
    for (int segment = 0; segment < 4; ++segment) {
      this->cpu.set_real_segment(segment, 0);
    }
    this->cpu.regs[4] = 0x1000;
    for (std::uint32_t vector = 0; vector < 32; ++vector) {
      this->write16(vector * 4, static_cast<std::uint16_t>(0x400 + vector));
      this->memory[0x400 + vector] = 0xF4;
    }
  }
  void run(std::initializer_list<int> code) {
    this->place(0x200, code);
    this->cpu.set_ip(0x200);
    for (int i = 0; i < 1000 && !this->cpu.halted(); ++i) {
      this->cpu.step();
    }
  }
  // The vector whose HLT the CPU has reached, or -1.
  [[nodiscard]] int vector() const {
    const std::uint32_t ip = this->cpu.ip();
    return ip > 0x400 && ip <= 0x420 ? static_cast<int>(ip) - 0x401 : -1;
  }
};

} // namespace

TEST_CASE("80186: PUSH SP stores the new value, the 80286 the old", "[i80186][x86]") {
  RealBench<X86Model::k80186> older;
  older.run({0x54, 0xF4});
  CHECK(older.word(0x0FFE) == 0x0FFE);
  RealBench<X86Model::k80286> newer;
  newer.run({0x54, 0xF4});
  CHECK(newer.word(0x0FFE) == 0x1000);
}

TEST_CASE("80186: flags 12 to 15 read as ones", "[i80186][x86]") {
  RealBench<X86Model::k80186> bench;
  bench.run({0x31, 0xC0, 0x50, 0x9D, 0x9C, 0x58, 0xF4}); // POPF of 0, PUSHF, POP AX
  CHECK(bench.cpu.regs[0] == 0xF002);
}

TEST_CASE("80186: a word at the end of a segment ends at its start", "[i80186][x86]") {
  RealBench<X86Model::k80186> bench;
  bench.memory[0xFFFF] = 0x34;
  bench.memory[0x0000] = 0x12;
  bench.run({0xA1, 0xFF, 0xFF, 0xF4});
  CHECK(bench.cpu.regs[0] == 0x1234);

  RealBench<X86Model::k80286> later;
  later.run({0xA1, 0xFF, 0xFF, 0xF4});
  CHECK(later.vector() == 13);
}

TEST_CASE("80186: an undefined opcode goes to interrupt 6 and points at itself", "[i80186][x86]") {
  RealBench<X86Model::k80186> bench;
  bench.run({0x90, 0x0F, 0x00});
  CHECK(bench.vector() == 6);
  CHECK(bench.word(0x0FFA) == 0x0201);
}

TEST_CASE("80186: a division error returns to the next instruction, the 80286's to the division", "[i80186][x86]") {
  RealBench<X86Model::k80186> older;
  older.run({0x31, 0xC9, 0xF7, 0xF1, 0x90});
  CHECK(older.vector() == 0);
  CHECK(older.word(0x0FFA) == 0x0204);
  RealBench<X86Model::k80286> newer;
  newer.run({0x31, 0xC9, 0xF7, 0xF1, 0x90});
  CHECK(newer.vector() == 0);
  CHECK(newer.word(0x0FFA) == 0x0202);
}

TEST_CASE("80186: the instructions it added", "[i80186][x86]") {
  RealBench<X86Model::k80186> bench;
  SECTION("PUSHA and POPA") {
    bench.run({0xB8, 0x11, 0x11, 0xB9, 0x22, 0x22, 0x60, 0x31, 0xC0, 0x31, 0xC9, 0x61, 0xF4});
    CHECK(bench.cpu.regs[0] == 0x1111);
    CHECK(bench.cpu.regs[1] == 0x2222);
    CHECK(bench.cpu.regs[4] == 0x1000);
  }
  SECTION("IMUL by an immediate, a shift by one, and BOUND") {
    bench.write16(0x800, 0);
    bench.write16(0x802, 10);
    bench.run({0xB9, 0x06, 0x00, 0x6B, 0xC1, 0xFD, 0xC1, 0xE0, 0x02, 0x62, 0x0E,
               0x00, 0x08, 0xB9, 0x0B, 0x00, 0x62, 0x0E, 0x00, 0x08, 0xF4});
    CHECK((bench.cpu.regs[0] & 0xFFFF) == 0xFFB8); // 6 * -3 * 4
    CHECK(bench.vector() == 5);
    CHECK(bench.word(0x0FFA) == 0x0210);
  }
  SECTION("shift counts are taken modulo 32") {
    bench.run({0xB8, 0x01, 0x00, 0xB1, 0x21, 0xD3, 0xE0, 0xF4});
    CHECK(bench.cpu.regs[0] == 2);
  }
  SECTION("ENTER and LEAVE") {
    bench.run({0xBD, 0x34, 0x12, 0xC8, 0x10, 0x00, 0x00, 0x89, 0xE0, 0xC9, 0xF4});
    CHECK(bench.cpu.regs[0] == 0x0FEE);
    CHECK(bench.cpu.regs[4] == 0x1000);
    CHECK(bench.cpu.regs[5] == 0x1234);
  }
  SECTION("REP OUTS and INS") {
    bench.write16(0x800, 0x7777);
    bench.run({0xBE, 0x00, 0x08, 0xBA, 0x00, 0x03, 0xB9, 0x01, 0x00, 0xF3,
               0x6F, 0xBF, 0x10, 0x08, 0xB9, 0x02, 0x00, 0xF3, 0x6D, 0xF4});
    CHECK(bench.last_port == 0x300);
    CHECK(bench.last_value == 0x7777);
    CHECK(bench.word(0x812) == 0x5A5A);
  }
}

TEST_CASE("80188: a word takes two bus cycles", "[i80186][x86]") {
  RealBench<X86Model::k80186> wide;
  RealBench<X86Model::k80188> narrow;
  wide.run({0xA1, 0x00, 0x08, 0xF4});
  narrow.run({0xA1, 0x00, 0x08, 0xF4});
  CHECK(narrow.cpu.regs[0] == wide.cpu.regs[0]);
  CHECK(narrow.cpu.cycles() > wide.cpu.cycles());
}
