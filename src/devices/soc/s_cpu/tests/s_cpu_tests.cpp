// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Super Nintendo's processor chip with a memory and nothing else: its arithmetic, its copies, its interrupts and
// the controllers' registers. The console's own test cartridge is in tests/roms/snes.

#include "devices/soc/s_cpu/s_cpu.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <vector>

using vitrine::devices::SCpu;

namespace {

struct Bench {
  std::vector<std::uint8_t> memory = std::vector<std::uint8_t>(0x20000);
  std::vector<std::uint8_t> written; // to the register 2118h
  std::int64_t time = 0;
  int lines = 0;
  unsigned pads = 0x9000; // the first one's sixteen bits
  int bit = 0;
  SCpu<Bench> cpu{*this, false};

  explicit Bench(std::initializer_list<std::uint8_t> program) {
    std::ranges::copy(program, memory.begin() + 0x8000);
    memory[0xFFFC] = 0x00;
    memory[0xFFFD] = 0x80;
    cpu.power_on();
  }
  void run(int instructions) {
    for (int count = 0; count < instructions; ++count) {
      cpu.execute();
    }
  }
  void run_until(std::uint16_t place) {
    for (int count = 0; count < 200'000 && cpu.core().pc != place; ++count) {
      cpu.execute();
    }
    REQUIRE(cpu.core().pc == place);
  }

  // ---- what the chip asks for ----
  std::uint8_t read(std::uint32_t address, std::uint8_t /*open*/) { return memory[address & 0x1FFFF]; }
  void write(std::uint32_t address, std::uint8_t value) {
    if ((address & 0xFFFF) == 0x2118) {
      written.push_back(value);
    }
    memory[address & 0x1FFFF] = value;
  }
  void advance(int clocks) { time += clocks; }
  void begin_line(int /*line*/) { ++lines; }
  int end_line() { return 225; }
  bool interlaced() { return false; }
  bool cartridge_interrupt() { return false; }
  void latch_pads(bool on) { bit = on ? 0 : bit; }
  unsigned read_pad(int port) { return port == 0 && bit < 16 ? pads >> (15 - bit++) & 1U : 0U; }
  void set_io_port(std::uint8_t /*before*/, std::uint8_t /*now*/) {}
};

} // namespace

TEST_CASE("S-CPU: a product in eight cycles, a quotient in sixteen", "[s_cpu]") {
  // lda #199 / sta $4202 / lda #165 / sta $4203 / nop x4 / lda $4216 / xba / lda $4217
  Bench bench({0xA9, 199,  0x8D, 0x02, 0x42, 0xA9, 165,  0x8D, 0x03, 0x42, 0xEA,
               0xEA, 0xEA, 0xEA, 0xAD, 0x16, 0x42, 0xEB, 0xAD, 0x17, 0x42});
  bench.run_until(0x8015);
  CHECK((bench.cpu.core().a & 0xFF) == (199 * 165) >> 8);
  CHECK(bench.cpu.core().a >> 8 == ((199 * 165) & 0xFF));

  // lda #$22 / sta $4204 / lda #$C8 / sta $4205 / lda #199 / sta $4206 / nop x8 / lda $4214 / xba / lda $4216
  Bench other({0xA9, 0x22, 0x8D, 0x04, 0x42, 0xA9, 0xC8, 0x8D, 0x05, 0x42, 0xA9, 199,  0x8D, 0x06, 0x42,
               0xEA, 0xEA, 0xEA, 0xEA, 0xEA, 0xEA, 0xEA, 0xEA, 0xAD, 0x14, 0x42, 0xEB, 0xAD, 0x16, 0x42});
  other.run_until(0x801E);
  CHECK(other.cpu.core().a >> 8 == ((51234 / 199) & 0xFF));
  CHECK((other.cpu.core().a & 0xFF) == 51234 % 199);
}

TEST_CASE("S-CPU: a copy to a register", "[s_cpu]") {
  // the first channel: eight bytes from 9000h to 2118h, then lda #1 / sta $420B / nop / nop
  Bench bench({0x9C, 0x00, 0x43, 0xA9, 0x18, 0x8D, 0x01, 0x43, 0x9C, 0x02, 0x43, 0xA9,
               0x90, 0x8D, 0x03, 0x43, 0x9C, 0x04, 0x43, 0xA9, 0x08, 0x8D, 0x05, 0x43,
               0x9C, 0x06, 0x43, 0xA9, 0x01, 0x8D, 0x0B, 0x42, 0xEA, 0xEA, 0xEA});
  for (std::size_t index = 0; index < 9; ++index) {
    bench.memory[0x9000 + index] = static_cast<std::uint8_t>(0x30 + index);
  }
  bench.run_until(0x8020);
  const std::int64_t before = bench.time;
  bench.run(2);
  CHECK(bench.written == std::vector<std::uint8_t>{0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37});
  // eight clocks for each byte, for the channel and for the beginning, and up to the two clocks' meeting
  const std::int64_t taken = bench.time - before - 2 * 14;
  CHECK(taken >= 80 + 2);
  CHECK(taken <= 80 + 8 + 8 + 40);
}

TEST_CASE("S-CPU: a frame has 262 lines, and an interrupt when the picture ends", "[s_cpu]") {
  // lda #$80 / sta $4200 / here: bra here; the handler: inc $10 / lda $4210 / rti
  Bench bench({0xA9, 0x80, 0x8D, 0x00, 0x42, 0x80, 0xFE});
  const std::vector<std::uint8_t> handler = {0xE6, 0x10, 0xAD, 0x10, 0x42, 0x40};
  std::ranges::copy(handler, bench.memory.begin() + 0x8100);
  bench.memory[0xFFFA] = 0x00;
  bench.memory[0xFFFB] = 0x81;
  while (bench.time < 10 * 262 * 1364) {
    bench.run(1);
  }
  CHECK(bench.memory[0x10] == 10);
  CHECK(bench.lines >= 2620);
  CHECK(bench.lines <= 2621);
}

TEST_CASE("S-CPU: it reads the controllers by itself", "[s_cpu]") {
  // lda #$01 / sta $4200 / here: bra here
  Bench bench({0xA9, 0x01, 0x8D, 0x00, 0x42, 0x80, 0xFE});
  while (bench.time < 235 * 1364) {
    bench.run(1);
  }
  // lda $4219 / xba / lda $4218
  const std::vector<std::uint8_t> look = {0xAD, 0x19, 0x42, 0xEB, 0xAD, 0x18, 0x42};
  std::ranges::copy(look, bench.memory.begin() + 0x8200);
  bench.cpu.core().pc = 0x8200;
  bench.run_until(0x8207);
  CHECK(bench.cpu.core().a == 0x9000);
}
