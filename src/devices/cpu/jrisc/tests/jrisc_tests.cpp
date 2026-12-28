// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The instructions' results are also checked by tests/roms/jaguar on both processors in their machine.

#include "devices/cpu/jrisc/jrisc.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <initializer_list>
#include <map>
#include <string>

namespace {
using namespace vitrine::devices;

constexpr int kOutside = 20; // how long an access there takes

struct Link {
  std::map<std::uint32_t, std::uint32_t> memory; // long words
  int calls = 0;

  template <bool kDsp>
  std::uint32_t risc_read(std::uint32_t address, int bytes) {
    const std::uint32_t whole = memory[address & ~3U];
    return bytes == 4 ? whole : bytes == 2 ? whole >> ((address & 2) != 0 ? 0 : 16) & 0xFFFF : 0;
  }
  template <bool kDsp>
  void risc_write(std::uint32_t address, std::uint32_t value, int /*bytes*/) {
    memory[address & ~3U] = value;
  }
  template <bool kDsp>
  int risc_wait(std::uint32_t /*address*/, int /*bytes*/, bool /*write*/, std::int64_t /*time*/) {
    return kOutside;
  }
  template <bool kDsp>
  std::uint32_t risc_local_read(std::uint32_t /*address*/) {
    return 0;
  }
  template <bool kDsp>
  void risc_local_write(std::uint32_t /*address*/, std::uint32_t /*value*/) {}
  template <bool kDsp>
  void risc_calls_host() {
    ++calls;
  }
};

constexpr std::uint16_t op(unsigned code, unsigned first = 0, unsigned second = 0) {
  return static_cast<std::uint16_t>(code << 10 | first << 5 | second);
}
constexpr std::uint16_t kNop = op(57);
constexpr std::uint16_t kForever = op(53, 31); // JR to itself

template <bool kDsp>
struct Bench {
  using Cpu = JaguarRisc<Link, kDsp>;
  Link link;
  Cpu cpu{link};

  void put(std::uint32_t offset, std::initializer_list<std::uint16_t> program) {
    std::uint32_t at = Cpu::kRamStart + offset;
    for (const std::uint16_t word : program) {
      const std::uint32_t old = cpu.read_ram(at);
      cpu.write_ram(at, (at & 2) != 0 ? (old & 0xFFFF0000) | word : (old & 0xFFFF) | std::uint32_t{word} << 16);
      at += 2;
    }
  }
  // From the start of the memory, until the program stands at a jump to itself.
  void run(std::initializer_list<std::uint16_t> program, int ticks = 200) {
    put(0, program);
    cpu.write_register(0x10, Cpu::kRamStart);
    cpu.write_register(0x14, 1);
    cpu.run(cpu.time() + ticks);
  }
  // How long the program takes to come past so many words.
  std::int64_t ticks_to(std::initializer_list<std::uint16_t> program, std::uint32_t words) {
    put(0, program);
    cpu.write_register(0x10, Cpu::kRamStart);
    cpu.write_register(0x14, 1);
    const std::int64_t begun = cpu.time();
    while (cpu.pc() < Cpu::kRamStart + 2 * words)
      cpu.run(cpu.time() + 1);
    return cpu.time() - begun;
  }
};
using Gpu = Bench<false>;
using Dsp = Bench<true>;

} // namespace

TEST_CASE("Jaguar RISC: the instruction after a jump is executed", "[jrisc]") {
  Gpu bench;
  // moveq 1,r0; jr over the next but one; addq 2,r0; addq 4,r0; addq 8,r0; itself
  bench.run({op(35, 1, 0), op(53, 2), op(2, 2, 0), op(2, 4, 0), op(2, 8, 0), kForever, kNop});
  CHECK(bench.cpu.reg(0) == 1 + 2 + 8);
}

TEST_CASE("Jaguar RISC: a conditional jump looks at the flags", "[jrisc]") {
  Gpu bench;
  bench.cpu.set_reg(1, 5);
  // subq 1,r1; jr nz back to it; addq 1,r0
  bench.run({op(6, 1, 1), op(53, 30, 1), op(2, 1, 0), kForever, kNop});
  CHECK(bench.cpu.reg(1) == 0);
  CHECK(bench.cpu.reg(0) == 5);
}

TEST_CASE("Jaguar RISC: a result two ticks late holds up the next that wants it", "[jrisc]") {
  Gpu bench;
  const auto apart = bench.ticks_to({op(2, 1, 0), op(2, 1, 1), kNop, kForever, kNop}, 2);
  const auto joined = bench.ticks_to({op(2, 1, 0), op(2, 1, 0), kNop, kForever, kNop}, 2);
  CHECK(apart == 2);
  CHECK(joined == 3);
}

TEST_CASE("Jaguar RISC: a divide goes on beside the program, and leaves what is left as it is", "[jrisc]") {
  Gpu bench;
  bench.cpu.set_reg(1, 7);
  bench.cpu.set_reg(2, 100);
  CHECK(bench.ticks_to({op(21, 1, 2), kNop, kNop, kForever, kNop}, 3) == 3);
  bench.cpu.run(bench.cpu.time() + 40);
  CHECK(bench.cpu.reg(2) == 14);
  CHECK(bench.cpu.read_register(0x1C) == 0xFFFFFFFB); // 2, short of a 7

  bench.cpu.set_reg(2, 100);
  CHECK(bench.ticks_to({op(21, 1, 2), op(2, 1, 2), kNop, kForever, kNop}, 2) == 18);
  CHECK(bench.cpu.reg(2) == 15);
}

TEST_CASE("Jaguar RISC: a load from outside is waited for only where it is wanted", "[jrisc]") {
  Gpu bench;
  bench.link.memory[0x1000] = 0x12345678;
  bench.cpu.set_reg(1, 0x1000);
  CHECK(bench.ticks_to({op(41, 1, 2), kNop, kNop, kForever, kNop}, 3) == 3);
  CHECK(bench.cpu.reg(2) == 0x12345678);
  CHECK(bench.ticks_to({op(41, 1, 2), op(34, 2, 3), kNop, kForever, kNop}, 2) >= kOutside);
  CHECK(bench.cpu.reg(3) == 0x12345678);
}

TEST_CASE("Jaguar RISC: an interrupt takes the first bank and keeps the place in the program", "[jrisc]") {
  Dsp bench;
  bench.cpu.write_register(0, 0x4000 | 1U << 5); // the second bank, and the converter's interrupt
  bench.put(0x10, {op(35, 9, 5), kForever, kNop});
  bench.cpu.write_register(0x10, Dsp::Cpu::kRamStart + 0x80);
  bench.put(0x80, {op(35, 3, 5), kForever, kNop});
  bench.cpu.write_register(0x14, 1);
  bench.cpu.write_register(0, 0x4000 | 1U << 5);
  bench.cpu.run(20);
  CHECK(bench.cpu.reg_of_bank(1, 5) == 3);
  CHECK(bench.cpu.reg_of_bank(0, 5) == 0);

  bench.cpu.write_register(0, 1U << 5); // to the first bank, for its stack
  bench.cpu.set_reg(31, Dsp::Cpu::kRamStart + 0x1000);
  bench.cpu.write_register(0, 0x4000 | 1U << 5);
  bench.cpu.interrupt(1);
  bench.cpu.run(100);
  CHECK(bench.cpu.reg_of_bank(0, 5) == 9);
  CHECK((bench.cpu.read_register(0) & 8) != 0);
  CHECK(bench.cpu.reg_of_bank(0, 31) == Dsp::Cpu::kRamStart + 0xFFC);
  // Two before what is next; that is the jump or what stands after it.
  CHECK((bench.cpu.read_ram(Dsp::Cpu::kRamStart + 0xFFC) & ~7U) == Dsp::Cpu::kRamStart + 0x80);
}

TEST_CASE("Jaguar RISC: the DSP adds up 40 bits and steps in rings", "[jrisc]") {
  Dsp bench;
  bench.cpu.set_reg(1, 0x7FFF);
  bench.cpu.set_reg(2, 0x7FFF);
  // imultn r1,r2; imacn twice; resmac r3; sat32s r3
  bench.run({op(18, 1, 2), op(20, 1, 2), op(20, 1, 2), op(19, 0, 3), op(42, 0, 3), kForever, kNop});
  CHECK(bench.cpu.reg(3) == 0x3FFF0001U * 3U); // more than 31 bits, and the upper eight are still 0: it isn't held
  bench.cpu.write_register(0x18, ~0xFU);
  bench.cpu.set_reg(4, 0x10E);
  bench.run({op(63, 4, 4), kForever, kNop}); // addqmod
  CHECK(bench.cpu.reg(4) == 0x102);
}

TEST_CASE("Jaguar RISC: a register makes it call the 68000", "[jrisc]") {
  Gpu bench;
  bench.cpu.write_register(0x14, 2);
  CHECK(bench.link.calls == 1);
  CHECK_FALSE(bench.cpu.running());
}

TEST_CASE("Jaguar RISC: its instructions in Atari's notation", "[jrisc]") {
  const auto text = [](std::uint16_t word, bool dsp) {
    return jaguar_risc_disassemble(0xF03000, {word, 0x5678, 0x1234}, dsp).text;
  };
  CHECK(text(op(0, 1, 2), false).starts_with("add"));
  CHECK(text(op(38, 0, 2), false).find("12345678") != std::string::npos);
  CHECK(jaguar_risc_disassemble(0xF03000, {op(38, 0, 2), 0x5678, 0x1234}, false).bytes == 6);
  CHECK(text(op(32, 1, 2), false).starts_with("sat8"));
  CHECK(text(op(32, 1, 2), true).starts_with("subqmod"));
}
