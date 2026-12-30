// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/m68705p3/m68705p3.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <initializer_list>
#include <vector>

namespace {

struct Board {
  int cycles = 0;
  std::array<std::uint8_t, 3> pins{};
  std::array<int, 3> out{};
  std::array<int, 3> direction{};
  void mcu_cycles(int count) { cycles += count; }
  std::uint8_t mcu_port_in(int port) { return pins[static_cast<std::size_t>(port)]; }
  void mcu_port_out(int port, std::uint8_t value, std::uint8_t driven) {
    out[static_cast<std::size_t>(port)] = value;
    direction[static_cast<std::size_t>(port)] = driven;
  }
};
using Mcu = vitrine::devices::M68705p3<Board>;

constexpr std::uint8_t kNop = 0x9d;

std::vector<std::uint8_t> program(std::initializer_list<int> code, int options = 0) {
  std::vector<std::uint8_t> rom(Mcu::kRomSize, kNop);
  std::size_t at = 0x100;
  for (const int byte : code) {
    rom[at++] = static_cast<std::uint8_t>(byte);
  }
  rom[0x784] = static_cast<std::uint8_t>(options);
  const std::array<std::uint8_t, 8> vectors{0x02, 0x00, 0x02, 0x80, 0x03, 0x00, 0x01, 0x00};
  std::ranges::copy(vectors, rom.begin() + 0x7f8);
  return rom;
}
void run(Mcu& mcu, int instructions) {
  for (int i = 0; i < instructions; ++i) {
    mcu.step();
  }
}

} // namespace

TEST_CASE("The 68705P3's instructions take the first 6805s' cycles", "[m68705p3]") {
  Board board;
  // LDA #$5A; STA $10; INC $10; BSET 7,$10; BRSET 7,$10,+0; JSR $0300 (which is NOPs)
  Mcu mcu(board, program({0xa6, 0x5a, 0xb7, 0x10, 0x3c, 0x10, 0x1e, 0x10, 0x0e, 0x10, 0x00, 0xcd, 0x03, 0x00}));
  mcu.power_on();
  run(mcu, 6);
  CHECK(mcu.ram()[0] == 0xdb);
  CHECK(board.cycles == 2 + 5 + 6 + 7 + 10 + 8);
  CHECK(mcu.processor().pc() == 0x300);
  CHECK(mcu.processor().sp() == 0x7d);
}

TEST_CASE("The 68705P3's stack goes round in its own 32 bytes", "[m68705p3]") {
  Board board;
  Mcu mcu(board, program({0xad, 0xfe})); // BSR to itself
  mcu.power_on();
  run(mcu, 16);
  CHECK(mcu.processor().sp() == 0x7f);
}

TEST_CASE("The 68705P3's ports have a direction for each line", "[m68705p3]") {
  Board board;
  board.pins = {0x3c, 0xff, 0x05};
  // LDA #$F0; STA $04; LDA #$AA; STA $00; LDA $00; TAX; LDA $02; LDA $04
  Mcu mcu(board, program({0xa6, 0xf0, 0xb7, 0x04, 0xa6, 0xaa, 0xb7, 0x00, 0xb6, 0x00, 0x97, 0xb6, 0x02, 0xb6, 0x04}));
  mcu.power_on();
  run(mcu, 6);
  CHECK(board.out[0] == 0xaa);
  CHECK(board.direction[0] == 0xf0);
  CHECK(mcu.processor().x() == 0xac);
  run(mcu, 1);
  CHECK(mcu.processor().a() == 0xf5);
  run(mcu, 1);
  CHECK(mcu.processor().a() == 0xff);
}

TEST_CASE("The 68705P3's timer interrupts when it reaches zero and goes on", "[m68705p3]") {
  Board board;
  // LDA #20; STA $08; CLR $09; CLI; then NOPs
  const std::initializer_list<int> code{0xa6, 20, 0xb7, 0x08, 0x3f, 0x09, 0x9a};
  Mcu mcu(board, program(code, 0x40));
  mcu.power_on();
  run(mcu, 2);
  board.cycles = 0;
  while (mcu.processor().pc() != 0x200) {
    REQUIRE(board.cycles < 100);
    mcu.step();
  }
  CHECK(board.cycles == 20 + 11);

  // The control register's divider, where the options don't rule: by 4.
  Mcu slow(board, program({0xa6, 20, 0xb7, 0x08, 0xa6, 0x02, 0xb7, 0x09, 0x9a}));
  slow.power_on();
  run(slow, 4);
  board.cycles = 0;
  while (slow.processor().pc() != 0x200) {
    REQUIRE(board.cycles < 200);
    slow.step();
  }
  CHECK(board.cycles > 60);
  CHECK(board.cycles < 100);
}
