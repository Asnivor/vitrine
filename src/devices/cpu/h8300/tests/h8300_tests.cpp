// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/h8300/h8300.h"
#include "devices/cpu/h8300/h8300_disassembler.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

namespace {

constexpr std::uint16_t kStart = 0x1000;

// 64K of RAM that is as fast as the chip's own.
struct Board {
  using Cpu = vitrine::devices::H8300<Board>;

  Board(std::initializer_list<std::uint8_t> program) {
    std::ranges::copy(program, memory.begin() + kStart);
    memory[0] = kStart >> 8;
    cpu.power_on();
    cpu.set_reg(7, 0x4000);
  }
  std::uint8_t h8_read(std::uint16_t address) { return memory[address]; }
  void h8_write(std::uint16_t address, std::uint8_t value) { memory[address] = value; }
  std::uint16_t h8_read_word(std::uint16_t address) { return static_cast<std::uint16_t>(word(address)); }
  void h8_write_word(std::uint16_t address, std::uint16_t value) {
    memory[address] = static_cast<std::uint8_t>(value >> 8);
    memory[address + 1U] = static_cast<std::uint8_t>(value & 0xFF);
  }
  static int h8_states(std::uint16_t /*address*/, bool /*word*/) { return 2; }

  int run(int steps) {
    int states = 0;
    for (int step = 0; step < steps; ++step) {
      states += cpu.step();
    }
    return states;
  }
  [[nodiscard]] unsigned word(std::size_t at) const { return static_cast<unsigned>(memory[at]) << 8 | memory[at + 1]; }
  // H, N, Z, V and C.
  [[nodiscard]] unsigned flags() const { return cpu.ccr() & 0x2FU; }

  std::array<std::uint8_t, 0x10001> memory{};
  Cpu cpu{*this};
};

constexpr unsigned kHalf = 0x20, kNegative = 8, kZero = 4, kOverflow = 2, kCarry = 1;

} // namespace

TEST_CASE("H8/300: sums and their flags", "[h8300]") {
  Board board{0xF8, 0x7F, 0x88, 0x01,                          // mov.b #7Fh, r0l; add.b #1, r0l
              0xF8, 0x38, 0x88, 0x45, 0x0F, 0x08,              // 38h + 45h, daa
              0xF8, 0x12, 0xF0, 0x34, 0x18, 0x08, 0x1F, 0x08}; // 12h - 34h, das
  board.run(2);
  CHECK(board.cpu.reg(0) == 0x0080);
  CHECK(board.flags() == (kHalf | kNegative | kOverflow));
  board.run(3);
  CHECK(board.cpu.reg(0) == 0x0083);
  board.run(3);
  CHECK((board.flags() & kCarry) != 0);
  CHECK(board.cpu.reg(0) == 0x34DE);
  board.run(1);
  CHECK(board.cpu.reg(0) == 0x3478);
  CHECK((board.flags() & kCarry) != 0);
}

TEST_CASE("H8/300: every decimal sum and difference", "[h8300]") {
  const auto packed = [](unsigned value) { return static_cast<std::uint8_t>(value / 10 % 10 << 4 | value % 10); };
  Board board{0x08, 0x08, 0x0F, 0x08}; // add.b r0h, r0l; daa r0l
  Board minus{0x18, 0x08, 0x1F, 0x08}; // sub.b r0h, r0l; das r0l
  bool right = true;
  for (unsigned first = 0; first < 100; ++first) {
    for (unsigned second = 0; second < 100; ++second) {
      const auto both = static_cast<std::uint16_t>(packed(second) << 8 | packed(first));
      board.cpu.set_pc(kStart);
      board.cpu.set_reg(0, both);
      board.run(2);
      right = right && (board.cpu.reg(0) & 0xFF) == packed(first + second);
      right = right && ((board.flags() & kCarry) != 0) == (first + second > 99);
      minus.cpu.set_pc(kStart);
      minus.cpu.set_reg(0, both);
      minus.run(2);
      right = right && (minus.cpu.reg(0) & 0xFF) == packed(100 + first - second);
      right = right && ((minus.flags() & kCarry) != 0) == (first < second);
    }
  }
  CHECK(right);
}

TEST_CASE("H8/300: words, and Z over several bytes", "[h8300]") {
  Board board{0x79, 0x00, 0x0F, 0xFF, 0x79, 0x01, 0x70, 0x01, 0x09, 0x10, // 0FFFh + 7001h
              0xA8, 0x00, 0xB0, 0x80,                                     // cmp.b #0, r0l; subx #80h, r0h
              0xF8, 0x01, 0xA8, 0x00, 0xB0, 0x00};                        // Z is gone, and stays gone
  board.run(3);
  CHECK(board.cpu.reg(0) == 0x8000);
  CHECK(board.flags() == (kHalf | kNegative | kOverflow));
  board.run(2);
  CHECK(board.cpu.reg(0) == 0x0000);
  CHECK(board.flags() == kZero);
  board.run(3);
  CHECK(board.flags() == 0);
}

TEST_CASE("H8/300: products, quotients and shifts", "[h8300]") {
  Board board{0x50, 0x20, 0x51, 0xA1,              // mulxu r2h, r0; divxu r2l, r1
              0x10, 0x8B, 0x11, 0x8B, 0x12, 0x0B}; // shal r3l; shar r3l; rotxl r3l
  board.cpu.set_reg(0, 0x55C8);
  board.cpu.set_reg(1, 1000);
  board.cpu.set_reg(2, 0x6407);
  board.cpu.set_reg(3, 0x0041);
  CHECK(board.run(1) == 14);
  CHECK(board.cpu.reg(0) == 20000);
  CHECK(board.run(1) == 14);
  CHECK(board.cpu.reg(1) == 0x068E);
  board.run(1);
  CHECK(board.cpu.reg(3) == 0x82);
  CHECK(board.flags() % kHalf == (kNegative | kOverflow));
  board.run(1);
  CHECK(board.cpu.reg(3) == 0xC1);
  CHECK(board.flags() % kHalf == kNegative);
  board.run(1);
  CHECK(board.cpu.reg(3) == 0x82);
  CHECK(board.flags() % kHalf == (kNegative | kCarry));
}

TEST_CASE("H8/300: bits, in registers and in memory", "[h8300]") {
  Board board{0x7D, 0x10, 0x70, 0x50,  // bset #5, @r1
              0x7C, 0x10, 0x73, 0x50,  // btst #5, @r1
              0x7E, 0x20, 0x77, 0xD0,  // bild #5, @FF20h
              0x67, 0x0A, 0x60, 0x2A,  // bst #0, r2l; bset r2h, r2l
              0x7F, 0x20, 0x67, 0xF0}; // bist #7, @FF20h
  board.cpu.set_reg(1, 0x3000);
  board.cpu.set_reg(2, 0x0300);
  CHECK(board.run(1) == 8);
  CHECK(board.memory[0x3000] == 0x20);
  CHECK(board.run(1) == 6);
  CHECK((board.flags() & kZero) == 0);
  board.run(1);
  CHECK((board.flags() & kCarry) != 0);
  board.run(2);
  CHECK(board.cpu.reg(2) == 0x0309);
  board.run(1);
  CHECK(board.memory[0xFF20] == 0x00);
}

TEST_CASE("H8/300: moves, and how long they take", "[h8300]") {
  Board board{0x6D, 0x71, 0x6D, 0xF1,  // mov.w @r7+, r1; mov.w r1, @-r7
              0x6F, 0x72, 0x00, 0x02,  // mov.w @(2, r7), r2
              0x6E, 0xFA, 0xFF, 0xFF,  // mov.b r2l, @(-1, r7)
              0x6B, 0x03, 0x40, 0x03}; // mov.w @4003h, r3: from 4002h
  board.h8_write_word(0x4000, 0x8001);
  board.h8_write_word(0x4002, 0x1234);
  CHECK(board.run(1) == 6);
  CHECK(board.cpu.reg(7) == 0x4002);
  CHECK(board.run(1) == 6);
  CHECK(board.cpu.reg(7) == 0x4000);
  CHECK(board.flags() == kNegative);
  CHECK(board.run(1) == 6);
  CHECK(board.cpu.reg(2) == 0x1234);
  CHECK(board.run(1) == 6);
  CHECK(board.memory[0x3FFF] == 0x34);
  board.run(1);
  CHECK(board.cpu.reg(3) == 0x1234);
}

TEST_CASE("H8/300: a block", "[h8300]") {
  Board board{0x7B, 0x5C, 0x59, 0x8F};
  board.memory[0x2000] = 1;
  board.memory[0x2002] = 3;
  board.cpu.set_reg(4, 0x1103);
  board.cpu.set_reg(5, 0x2000);
  board.cpu.set_reg(6, 0x3000);
  CHECK(board.run(1) == 4 * 3 + 8);
  CHECK(board.memory[0x3000] == 1);
  CHECK(board.memory[0x3002] == 3);
  CHECK(board.cpu.reg(4) == 0x1100);
  CHECK(board.cpu.reg(5) == 0x2003);
  CHECK(board.cpu.reg(6) == 0x3003);
}

TEST_CASE("H8/300: calls, branches and interrupts", "[h8300]") {
  Board board{0x5E, 0x00, 0x10, 0x08, // jsr 1008h
              0x07, 0x00, 0x00, 0x00, // ldc #0, ccr; nop
              0x54, 0x70};            // rts
  board.h8_write_word(32, 0x1100);
  board.memory[0x1100] = 0x56; // rte
  CHECK(board.run(1) == 8);
  CHECK(board.cpu.pc() == 0x1008);
  CHECK(board.word(0x3FFE) == 0x1004);
  CHECK(board.run(1) == 8);
  CHECK(board.cpu.pc() == 0x1004);
  CHECK_FALSE(board.cpu.accepts());
  board.run(1);
  CHECK_FALSE(board.cpu.accepts()); // not right after the flags were loaded
  board.run(1);
  REQUIRE(board.cpu.accepts());
  board.cpu.interrupt(16);
  CHECK(board.cpu.pc() == 0x1100);
  CHECK_FALSE(board.cpu.accepts());
  CHECK(board.word(0x3FFE) == 0x1008);
  CHECK(board.run(1) == 10);
  CHECK(board.cpu.pc() == 0x1008);
  CHECK(board.cpu.ccr() == 0);
}

TEST_CASE("H8/300: a state in the middle", "[h8300]") {
  Board board{0xF8, 0x01, 0x0A, 0x08, 0x01, 0x80}; // mov.b #1, r0l; inc r0l; sleep
  board.run(1);
  std::vector<std::byte> saved;
  auto out = vitrine::emu::StateArchive::writer(saved);
  board.cpu.sync_state(out);
  board.run(2);
  CHECK(board.cpu.sleeping());
  auto in = vitrine::emu::StateArchive::reader(saved);
  board.cpu.sync_state(in);
  CHECK_FALSE(board.cpu.sleeping());
  board.run(1);
  CHECK(board.cpu.reg(0) == 2);
}

TEST_CASE("H8/300: the listing", "[h8300]") {
  struct Line {
    std::array<std::uint8_t, 4> code;
    const char* text;
    int length;
  };
  const std::array<Line, 16> lines = {{{{0x79, 0x07, 0xFF, 0x80}, "mov.w #$FF80, r7", 4},
                                       {{0x6A, 0x88, 0xFF, 0x86}, "mov.b r0l, @$FF86", 4},
                                       {{0x28, 0xBE, 0, 0}, "mov.b @$FFBE, r0l", 2},
                                       {{0x6D, 0xF6, 0, 0}, "mov.w r6, @-r7", 2},
                                       {{0x6D, 0x76, 0, 0}, "mov.w @r7+, r6", 2},
                                       {{0x6F, 0x76, 0x00, 0x0C}, "mov.w @($000C, r7), r6", 4},
                                       {{0x46, 0xFC, 0, 0}, "bne $0FFE", 2},
                                       {{0x5E, 0x00, 0x12, 0x34}, "jsr $1234", 4},
                                       {{0x7C, 0x60, 0x73, 0x70}, "btst #7, @r6", 4},
                                       {{0x7F, 0xB7, 0x72, 0x00}, "bclr #0, @$FFB7", 4},
                                       {{0x77, 0x7D, 0, 0}, "bld #7, r5l", 2},
                                       {{0xB5, 0x01, 0, 0}, "subx #$01, r5h", 2},
                                       {{0x0B, 0x86, 0, 0}, "adds #2, r6", 2},
                                       {{0x51, 0x81, 0, 0}, "divxu r0l, r1", 2},
                                       {{0x7B, 0x5C, 0x59, 0x8F}, "eepmov", 4},
                                       {{0x52, 0x00, 0, 0}, "dwbe $5200", 2}}};
  for (const Line& line : lines) {
    const auto found = vitrine::devices::h8300_disassemble(kStart, line.code);
    CHECK(found.text == line.text);
    CHECK(found.length == line.length);
  }
}
