// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/sh2/sh7604.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <vector>

namespace {

// 64K everywhere, each access of which takes `access` clocks.
struct Board {
  using Cpu = vitrine::devices::Sh7604<Board>;
  static constexpr std::uint32_t kStart = 0x400;
  static constexpr std::uint32_t kStack = 0x8000;

  explicit Board(std::initializer_list<std::uint16_t> program) {
    put(0, kStart);
    put(4, kStack);
    std::uint32_t address = kStart;
    for (const std::uint16_t word : program) {
      memory[address] = static_cast<std::uint8_t>(word >> 8);
      memory[address + 1] = static_cast<std::uint8_t>(word);
      address += 2;
    }
    cpu.power_on(0);
  }
  void put(std::uint32_t address, std::uint32_t value) {
    for (std::uint32_t index = 0; index < 4; ++index) {
      memory[address + index] = static_cast<std::uint8_t>(value >> ((3 - index) * 8));
    }
  }
  [[nodiscard]] std::uint32_t get(std::uint32_t address) const {
    std::uint32_t value = 0;
    for (std::uint32_t index = 0; index < 4; ++index) {
      value = value << 8 | memory[(address + index) & 0xFFFF];
    }
    return value;
  }
  // Until the program is at `offset` from its start, or for so many instructions.
  void run(std::uint32_t offset) {
    constexpr int kMost = 2000;
    for (int count = 0; count < kMost && cpu.pc() != kStart + offset; ++count) {
      cpu.step();
    }
    REQUIRE(cpu.pc() == kStart + offset);
  }

  std::uint32_t sh2_read(Cpu& /*from*/, std::uint32_t address, int bytes, std::int64_t& time) {
    time += access;
    ++reads;
    return get(address) >> ((4 - bytes) * 8);
  }
  void sh2_read_line(Cpu& /*from*/, std::uint32_t address, std::span<std::uint32_t, 4> line, std::int64_t& time) {
    time += access;
    ++lines;
    for (std::uint32_t& word : line) {
      word = get(address);
      address += 4;
    }
  }
  void sh2_write(Cpu& /*from*/, std::uint32_t address, std::uint32_t value, int bytes, std::int64_t& time) {
    time += access;
    for (int index = bytes; index-- > 0; ++address) {
      memory[address & 0xFFFF] = static_cast<std::uint8_t>(value >> (index * 8));
    }
  }
  static std::uint8_t sh2_vector(Cpu& /*from*/, int /*level*/) { return 0; }
  static void sh2_transferred(Cpu& /*from*/, int /*channel*/) {}
  static void sh2_sent(Cpu& /*from*/, std::uint8_t /*value*/) {}

  std::vector<std::uint8_t> memory = std::vector<std::uint8_t>(0x10000);
  int access = 0;
  int reads = 0;
  int lines = 0;
  Cpu cpu{*this, false};
};

} // namespace

TEST_CASE("SH-2: a division bit by bit, sums with carry, a product of 64 bits", "[sh2]") {
  // DIV1 keeps its quotient's bits in T, which a loop's DT would spoil.
  Board board({0xD111, 0xE007, 0x4028, 0x0019, 0x3104, 0x3104, 0x3104, 0x3104, 0x3104, 0x3104,
               0x3104, 0x3104, 0x3104, 0x3104, 0x3104, 0x3104, 0x3104, 0x3104, 0x3104, 0x3104,
               0x4124, 0x611D, 0xE401, 0xE5FF, 0xE602, 0xE701, 0x0008, 0x357E, 0x346E, 0xE8FD,
               0xD903, 0x398D, 0x0A0A, 0x0B1A, 0xAFFE, 0x0009, 0x0001, 0x86A0, 0x4000, 0x0000});
  board.run(0x44);
  CHECK(board.cpu.reg(1) == 100'000 / 7);
  CHECK(board.cpu.reg(4) == 4);
  CHECK(board.cpu.reg(5) == 0);
  CHECK(board.cpu.reg(10) == 0xFFFFFFFF);
  CHECK(board.cpu.reg(11) == 0x40000000);
}

TEST_CASE("SH-2: the instruction after a jump comes first, and must not be a jump", "[sh2]") {
  Board board({0xE101, 0xA001, 0x7102, 0x7164, 0xB005, 0x7104, 0x6313, 0xA001, 0xAFFA, 0x0009, 0x0009, 0x000B, 0x7108});
  constexpr std::uint32_t kHandler = 0x600;
  constexpr std::uint32_t kBadSlot = 6;
  board.put(kBadSlot * 4, kHandler);
  board.run(kHandler - Board::kStart);
  CHECK(board.cpu.reg(1) == 15);
  CHECK(board.cpu.reg(3) == 15);
  CHECK(board.cpu.reg(15) == Board::kStack - 8);
  CHECK(board.get(Board::kStack - 8) == Board::kStart + 0x14); // where the jump goes
  CHECK(board.get(Board::kStack - 4) == board.cpu.status());
}

TEST_CASE("SH-2: what is loaded comes a clock later", "[sh2]") {
  Board board({0x6102, 0x0009, 0x321C, 0x0009, 0x6102, 0x321C});
  std::vector<std::int64_t> clocks;
  std::int64_t last = board.cpu.time();
  for (int count = 0; count < 6; ++count) {
    board.cpu.step();
    clocks.push_back(board.cpu.time() - last);
    last = board.cpu.time();
  }
  CHECK(clocks == std::vector<std::int64_t>{1, 1, 1, 1, 1, 2});
}

TEST_CASE("SH-2: the cache fetches lines and keeps them until they are purged", "[sh2]") {
  Board board({0xD006, 0xE111, 0x2010, 0xD206, 0x6322, 0x5421, 0x5521, 0xD605, 0x2612, 0x5721, 0xD804,
               0x5981, 0xAFFE, 0x0009, 0xFFFF, 0xFE92, 0x0000, 0x1000, 0x4000, 0x1000, 0x2000, 0x1000});
  board.put(0x1000, 0x11111111);
  board.put(0x1004, 0x22222222);
  board.run(0x0C); // the second load has been done
  CHECK(board.cpu.reg(3) == 0x11111111);
  const int lines = board.lines;
  board.put(0x1004, 0x33333333);
  board.run(0x18);
  CHECK(board.cpu.reg(4) == 0x22222222);
  CHECK(board.cpu.reg(5) == 0x22222222);
  CHECK(board.cpu.reg(7) == 0x33333333);
  CHECK(board.cpu.reg(9) == 0x33333333);
  CHECK(board.lines == lines + 2); // the program's next, and the purged one
}

TEST_CASE("SH-2: a word empties the cache with its lower byte", "[sh2]") {
  Board board({0xD005, 0xE101, 0x2010, 0xD205, 0x6322, 0x6401, 0xE111, 0x2011, 0x6522, 0xAFFE, 0x0009, 0x0009, 0xFFFF,
               0xFE92, 0x0000, 0x1000});
  board.put(0x1000, 0x11111111);
  board.run(0x0A);
  CHECK(board.cpu.reg(3) == 0x11111111);
  board.put(0x1000, 0x22222222);
  board.run(0x12);
  CHECK(board.cpu.reg(4) == 0x0101); // both bytes read as the register
  CHECK(board.cpu.reg(5) == 0x22222222);
}

TEST_CASE("SH-2: DMA in a burst, and its interrupt", "[sh2]") {
  Board board({0xDE0D, 0xD10E, 0x1E10, 0xD10E, 0x1E11, 0xE108, 0x1E12, 0xE148, 0x1E18, 0xE101, 0x1E1C, 0xD20B,
               0x910C, 0x2211, 0x910B, 0x1E13, 0xE100, 0x410E, 0xAFFE, 0x7B01, 0x7C01, 0x50E3, 0xE100, 0x1E13,
               0x002B, 0x0009, 0x0800, 0x5A15, 0xFFFF, 0xFF80, 0x0000, 0x1000, 0x0000, 0x2000, 0xFFFF, 0xFEE2});
  constexpr std::uint32_t kCame = 0x28;
  constexpr std::uint32_t kVector = 0x48;
  board.put(kVector * 4, Board::kStart + kCame);
  for (std::uint32_t index = 0; index < 9; ++index) {
    board.put(0x1000 + index * 4, 0x01010101 * (index + 1));
  }
  board.access = 1;
  board.run(kCame);
  for (std::uint32_t index = 0; index < 8; ++index) {
    CHECK(board.get(0x2000 + index * 4) == 0x01010101 * (index + 1));
  }
  CHECK(board.get(0x2020) == 0);
  CHECK((board.cpu.status() >> 4 & 15) == 8);
  board.run(0x24);
  CHECK(board.cpu.reg(0) == 0x5A17); // it has ended
  for (int count = 0; count < 20; ++count) {
    board.cpu.step();
  }
  CHECK(board.cpu.reg(12) == 1);
}

TEST_CASE("SH-2: a burst keeps the program from the DMA's own registers, too", "[sh2]") {
  // Corpse Killer (CD and 32X) counts while it asks whether the copy has ended, and stops it when it has counted
  // enough.
  Board board({0xDE08, 0xD109, 0x1E10, 0xD109, 0x1E11, 0xE140, 0x1E12, 0x910F, 0x1E13, 0xE101, 0x1E1C, 0x50E3, 0xE200,
               0x1E2C, 0x51E2, 0xAFFE, 0x0009, 0x0009, 0xFFFF, 0xFF80, 0x0000, 0x1000, 0x0000, 0x2000, 0x5A11, 0x0009});
  for (std::uint32_t index = 0; index < 0x40; ++index) {
    board.put(0x1000 + index * 4, 0x01010101 * (index + 1));
  }
  board.access = 7;
  board.run(0x1E);
  CHECK(board.cpu.reg(0) == 0x5A13); // at the first look
  CHECK(board.cpu.reg(1) == 0);
  CHECK(board.get(0x2000 + 0x3F * 4) == 0x40404040);
}

TEST_CASE("SH-2: after a jump in another jump's slot the handler goes back to where the first one leads", "[sh2]") {
  // Surgical Strike (CD and 32X) has one behind an RTS, and a handler that only returns.
  Board board({0xB004, 0xE101, 0xE202, 0xAFFE, 0x0009, 0x0009, 0x000B, 0xB001, 0x0009, 0x0009, 0x002B, 0x7301});
  constexpr std::uint32_t kVector = 6;
  board.put(kVector * 4, Board::kStart + 0x14);
  board.run(0x06);
  CHECK(board.cpu.reg(1) == 1);
  CHECK(board.cpu.reg(2) == 2);
  CHECK(board.cpu.reg(15) == Board::kStack);
}

TEST_CASE("SH-2: the divider takes its time, and tells of an overflow", "[sh2]") {
  Board board({0xDE08, 0xE1F9, 0x1E10, 0x910B, 0x1E11, 0x52E5, 0x53E4, 0x54E2, 0xE100, 0x1E10,
               0xE105, 0x1E11, 0x55E5, 0x56E2, 0xAFFE, 0x0009, 0x03E8, 0x0000, 0xFFFF, 0xFF00});
  board.run(0x0A);
  const std::int64_t start = board.cpu.time();
  board.run(0x0C);
  CHECK(board.cpu.time() - start >= 36);
  CHECK(board.cpu.reg(2) == static_cast<std::uint32_t>(-142));
  board.run(0x1C);
  CHECK(board.cpu.reg(3) == 6);
  CHECK(board.cpu.reg(4) == 0);
  CHECK(board.cpu.reg(5) == 0x7FFFFFFF);
  CHECK(board.cpu.reg(6) == 1);
}

TEST_CASE("SH-2: the free-running timer's interrupt, each time that it matches", "[sh2]") {
  Board board({0xDE0D, 0x9117, 0xD20D, 0x2211, 0xE150, 0xD20D, 0x2210, 0xE000, 0x80E4, 0xE064, 0x80E5, 0xE001,
               0x80E1, 0xE008, 0x2E00, 0xE100, 0x410E, 0xAFFE, 0x0009, 0x7C01, 0x84E1, 0x6D03, 0xE001, 0x80E1,
               0x002B, 0x0009, 0x0500, 0x0000, 0xFFFF, 0xFE10, 0xFFFF, 0xFE60, 0xFFFF, 0xFE67});
  constexpr std::uint32_t kCame = 0x26;
  constexpr std::uint32_t kVector = 0x50;
  board.put(kVector * 4, Board::kStart + kCame);
  board.run(0x22);
  const std::int64_t start = board.cpu.time();
  while (board.cpu.time() < start + 8 * 101 * 10 + 50) {
    board.cpu.step();
  }
  CHECK(board.cpu.reg(12) == 10);
  CHECK((board.cpu.reg(13) & 0x09) == 0x09);
}

TEST_CASE("SH-2: a program that waits is passed over, to the same clock", "[sh2]") {
  const std::initializer_list<std::uint16_t> program = {
      0xE001, 0xE1FE, 0x4118, 0x717F, 0x7113, 0x2100, // the cache on
      0xE205, 0x4218,                                 // R2: a word that is kept, R6: the same past the cache
      0xE620, 0x4628, 0x4618, 0x362C,                 //
      0xE700, 0xE000, 0x400E,                         // interrupts on
      0xE328, 0x4310, 0x8BFD,                         // a delay of forty rounds
      0x6462, 0x7801,                                 //
      0x6422, 0x2778, 0x89FC,                         // until R7 isn't 0
      0xE700, 0xAFF5, 0x0009,                         //
      0xE701, 0x7501, 0x002B, 0x0009,                 // the interrupt's routine
  };
  constexpr std::uint32_t kRoutine = 0x434, kVector = 66 * 4;
  Board plain(program), quick(program);
  plain.put(kVector, kRoutine);
  quick.put(kVector, kRoutine);
  plain.access = quick.access = 3;
  quick.cpu.look_for_waiting(true);
  std::int64_t now = 100;
  std::uint32_t chance = 1;
  int passed = 0;
  for (int turn = 0; turn < 60000; ++turn) { // the free timer, which nobody reads, comes round several times
    chance = chance * 1103515245 + 12345;
    now += chance >> 16 & 63;
    while (plain.cpu.time() < now) {
      plain.cpu.step();
    }
    while (quick.cpu.time() < now && !(quick.cpu.waits() && quick.cpu.wait_until(now))) {
      quick.cpu.step();
    }
    passed += quick.cpu.waits() ? 1 : 0;
    REQUIRE(quick.cpu.time() == plain.cpu.time());
    REQUIRE(quick.reads == plain.reads);
    const int level = (chance >> 24) < 16 ? 5 : 0;
    plain.cpu.set_interrupt(level);
    quick.cpu.set_interrupt(level);
    if (turn % 7 == 0) {
      quick.cpu.wake();
      REQUIRE(quick.cpu.pc() == plain.cpu.pc());
      for (int index = 0; index < 16; ++index) {
        REQUIRE(quick.cpu.reg(index) == plain.cpu.reg(index));
      }
    }
  }
  CHECK(passed > 30000);
  CHECK(plain.cpu.reg(8) > 100);
  CHECK(plain.cpu.reg(5) > 100);
}

TEST_CASE("SH-2: a program that waits for the timer's flag sees it at the same clock", "[sh2]") {
  const std::initializer_list<std::uint16_t> program = {
      0xE001, 0xE1FE, 0x4118, 0x717F, 0x7113, 0x2100, // the cache on
      0xE200, 0xE311,                                 // R4: the flags
      0xE4FE, 0x4418, 0x343C,                         //
      0x6040, 0xC882, 0x8DFC, 0x7601, // until the counter was captured or began again; R6 counts the rounds
      0x7501, 0x2420, 0xAFF8, 0x0009, // counts it, and clears them
  };
  Board plain(program), quick(program);
  plain.access = quick.access = 3;
  quick.cpu.look_for_waiting(true);
  std::int64_t now = 100;
  std::uint32_t chance = 1;
  int passed = 0;
  for (int turn = 0; turn < 300000; ++turn) {
    chance = chance * 1103515245 + 12345;
    now += chance >> 16 & 63;
    while (plain.cpu.time() < now) {
      plain.cpu.step();
    }
    while (quick.cpu.time() < now && !(quick.cpu.waits() && quick.cpu.wait_until(now))) {
      quick.cpu.step();
    }
    passed += quick.cpu.waits() ? 1 : 0;
    REQUIRE(quick.cpu.time() == plain.cpu.time());
    if ((chance >> 24) == 0) {
      plain.cpu.capture();
      quick.cpu.capture();
    }
    if (turn % 7 == 0) {
      quick.cpu.wake();
      REQUIRE(quick.cpu.pc() == plain.cpu.pc());
      REQUIRE(quick.cpu.reg(5) == plain.cpu.reg(5));
      REQUIRE(quick.cpu.reg(6) == plain.cpu.reg(6));
    }
  }
  CHECK(passed > 30000);
  CHECK(plain.cpu.reg(5) > 200); // the captures, and the counter's three rounds
}
