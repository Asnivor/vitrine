// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "devices/cpu/r3000/r3000.h"

#include <catch2/catch_test_macros.hpp>

#include <initializer_list>

namespace {
using vitrine::devices::R3000;

// One instruction port and a separate little-endian data port. Count actual
// fetches so cache tests can distinguish a hit from another read of the same word.
struct Rig {
  R3000 cpu;
  std::array<std::uint32_t, 64> program{};
  std::array<std::uint32_t, 64> data{};
  std::array<std::uint32_t, 64> cop{};
  unsigned fetches = 0;
  unsigned commands = 0;

  std::uint32_t fetch(std::uint32_t address, bool, std::uint64_t&) {
    ++fetches;
    return program[(address >> 2) & 63];
  }

  std::uint32_t read(std::uint32_t address, unsigned width, std::uint64_t&) {
    const auto value = data[(address >> 2) & 63] >> ((address & 3) * 8);
    return value & (0xffffffffu >> (32 - width * 8));
  }

  void write(std::uint32_t address, std::uint32_t value, std::uint32_t mask, std::uint64_t&) {
    auto& dest = data[(address >> 2) & 63];
    dest = (dest & ~mask) | (value & mask);
  }

  std::uint32_t read(unsigned index) const { return cop[index]; }
  void write(unsigned index, std::uint32_t value) { cop[index] = value; }
  unsigned command(std::uint32_t) {
    ++commands;
    return 15;
  }

  void run(unsigned count) {
    for (unsigned i = 0; i < count; ++i) {
      cpu.step(*this, *this);
    }
  }

  void execute(std::initializer_list<std::uint32_t> words) {
    unsigned index = 0;
    for (auto word : words) {
      program[index++] = word;
    }
    run(index);
  }
};

TEST_CASE("R3000 load retirement and cancellation", "[r3000][psx]") {
  Rig rig;
  rig.data[0] = 42;
  rig.data[1] = 99;
  SECTION("the consumer samples the old operand") {
    rig.execute({0x24010007, 0x8c010000, 0x24220001, 0x24230001});
    CHECK(rig.cpu.reg(2) == 8);
    CHECK(rig.cpu.reg(3) == 43);
  }
  SECTION("a direct write supersedes a delayed write") {
    rig.execute({0x8c010000, 0x24010007, 0, 0x24000001});
    CHECK(rig.cpu.reg(1) == 7);
    CHECK(rig.cpu.reg(0) == 0);
  }
  SECTION("a second load suppresses the first") {
    rig.execute({0x24010007, 0x8c010000, 0x8c010004, 0x24220001});
    CHECK(rig.cpu.reg(2) == 8);
    CHECK(rig.cpu.reg(1) == 99);
  }
  SECTION("a fault still retires the load") {
    rig.execute({0x8c010000, 0x8c010003});
    CHECK(rig.cpu.reg(1) == 42);
    CHECK(rig.cpu.control(R3000::kBadAddress) == 3);
    CHECK((rig.cpu.control(R3000::kCause) & 124) == 16);
  }
}

TEST_CASE("R3000 unaligned pairs forward the merge and preserve adjacent bytes", "[r3000][psx]") {
  for (unsigned offset = 0; offset < 4; ++offset) {
    CAPTURE(offset);
    Rig rig;
    rig.data[0] = 0x44332211;
    rig.data[1] = 0x88776655;
    rig.data[2] = 0xffffffff;
    rig.data[3] = 0xffffffff;
    rig.execute({0x88010003 + offset, 0x98010000 + offset, 0, 0xa801000b + offset, 0xb8010008 + offset});
    const auto expected = 0x8877665544332211ull >> (offset * 8);
    CHECK(rig.cpu.reg(1) == static_cast<std::uint32_t>(expected));
    const auto result = (static_cast<std::uint64_t>(rig.data[3]) << 32) | rig.data[2];
    const auto mask = 0xffffffffull << (offset * 8);
    CHECK(result == ((0x8877665544332211ull & mask) | ~mask));
  }
}

TEST_CASE("R3000 exceptions remember both outcomes of a branch", "[r3000][psx]") {
  for (bool taken : {false, true}) {
    Rig rig;
    rig.execute({taken ? 0x10000004u : 0x14000004u, 0x0000000c});
    CHECK(rig.cpu.pc() == 0xbfc00180);
    CHECK(rig.cpu.control(R3000::kEpc) == 0xbfc00000);
    CHECK(rig.cpu.control(R3000::kCause) == (taken ? 0xc0000020u : 0x80000020u));
    CHECK(rig.cpu.control(R3000::kTar) == (taken ? 0xbfc00014u : 0u));
  }
}

TEST_CASE("R3000 link is visible in the delay slot", "[r3000][psx]") {
  Rig rig;
  rig.execute({0x0c000010, 0x27e10000});
  CHECK(rig.cpu.reg(1) == 0xbfc00008);
  CHECK(rig.cpu.pc() == 0xb0000040);
}

TEST_CASE("R3000 signed overflow leaves the destination intact", "[r3000][psx]") {
  Rig rig;
  rig.execute({0x3c018000, 0x2021ffff});
  CHECK(rig.cpu.reg(1) == 0x80000000);
  CHECK((rig.cpu.control(R3000::kCause) & 124) == 48);
}

TEST_CASE("R3000 HI and LO interlock and divide edge cases", "[r3000][psx]") {
  Rig rig;
  SECTION("small negative multiplier") {
    rig.execute({0x2401fffe, 0x24020007, 0x00220018, 0x00001812});
    CHECK(rig.cpu.hi() == 0xffffffff);
    CHECK(rig.cpu.reg(3) == 0xfffffff2);
    CHECK(rig.cpu.clock() == 9);
  }
  SECTION("signed minimum divided by minus one") {
    rig.execute({0x3c018000, 0x2402ffff, 0x0022001a, 0x00001812});
    CHECK(rig.cpu.hi() == 0);
    CHECK(rig.cpu.reg(3) == 0x80000000);
    CHECK(rig.cpu.clock() == 39);
  }
  SECTION("negative dividend and zero divisor") {
    rig.execute({0x2401fffe, 0x0020001a, 0x00001810});
    CHECK(rig.cpu.reg(3) == 0xfffffffe);
    CHECK(rig.cpu.lo() == 1);
  }
}

TEST_CASE("R3000 isolation clears the tag without writing through to RAM", "[r3000][psx]") {
  Rig rig;
  rig.data[0] = 123;
  rig.execute({0x3c01fffe, 0x34020904, 0xac220130, 0x3c030001});
  rig.cpu.set_pc(0);
  rig.run(1);
  CHECK(rig.fetches == 8);
  rig.program[0] = 0x24040005;
  rig.cpu.set_pc(0x80000000);
  rig.run(1);
  CHECK(rig.fetches == 8);
  CHECK(rig.cpu.reg(4) == 0);
  rig.program[4] = 0x40836000; // MTC0 r3, SR
  rig.program[5] = 0xac000000; // SW zero, 0(zero)
  rig.cpu.set_pc(0xa0000010);
  rig.run(2);
  CHECK(rig.data[0] == 123);
  rig.cpu.set_pc(0);
  rig.run(1);
  CHECK(rig.cpu.reg(4) == 5);
  CHECK(rig.fetches == 14);
}

TEST_CASE("R3000 external interrupt uses the RAM vector after BEV clears", "[r3000][psx]") {
  Rig rig;
  rig.cpu.interrupt(true);
  rig.execute({0x34010401, 0x40816000, 0x24020001});
  CHECK(rig.cpu.pc() == 0x80000080);
  CHECK(rig.cpu.control(R3000::kEpc) == 0xbfc00008);
  CHECK(rig.cpu.control(R3000::kStatus) == 0x404);
  CHECK(rig.cpu.reg(2) == 0);
}

TEST_CASE("R3000 an interrupt on a coprocessor's command doesn't lose it", "[r3000][psx]") {
  // Silent Hill's drawing lists were damaged by it, and the console's BIOS goes on behind such a command.
  Rig rig;
  rig.cpu.interrupt(true);
  constexpr std::uint32_t kCommand = 0x4a180001; // RTPS
  SECTION("carried out, and EPC is at it") {
    rig.execute({0x3c014000, 0x34210401, 0x40816000, kCommand});
    CHECK(rig.commands == 1);
    CHECK(rig.cpu.pc() == 0x80000080);
    CHECK(rig.cpu.control(R3000::kEpc) == 0xbfc0000c);
  }
  SECTION("not with the coprocessor off") {
    rig.execute({0x34010401, 0x40816000, kCommand});
    CHECK(rig.commands == 0);
    CHECK(rig.cpu.control(R3000::kEpc) == 0xbfc00008);
  }
}

TEST_CASE("R3000 disassembly resolves PC-relative targets and signed offsets", "[r3000][psx]") {
  CHECK(R3000::disassemble(0x80000000, 0x1000ffff) == "beq r0, r0, 0x80000000");
  CHECK(R3000::disassemble(0, 0x8fa2fffc) == "lw r2, -4(r29)");
  CHECK(R3000::disassemble(0, 0x42000010) == "rfe");
}

} // namespace
