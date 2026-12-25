// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/m68hc05/m68hc05.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <initializer_list>
#include <vector>

namespace {

struct Board {
  std::uint64_t cycles = 0;
  std::array<std::uint8_t, 3> pins{};
  std::array<int, 3> out{};
  std::array<int, 3> direction{};
  void mcu_cycles(int count) { cycles += static_cast<std::uint64_t>(count); }
  std::uint8_t mcu_port_in(int port) { return pins[static_cast<std::size_t>(port)]; }
  void mcu_port_out(int port, std::uint8_t value, std::uint8_t driven) {
    out[static_cast<std::size_t>(port)] = value;
    direction[static_cast<std::size_t>(port)] = driven;
  }
};
using Mcu = vitrine::devices::M68hc05<Board>;

constexpr std::size_t kCode = 0x1000;

void put(std::vector<std::uint8_t>& rom, std::size_t address, std::initializer_list<int> bytes) {
  for (const int byte : bytes) {
    rom[address++ - Mcu::kRomStart] = static_cast<std::uint8_t>(byte);
  }
}
std::vector<std::uint8_t> program(std::initializer_list<int> code) {
  std::vector<std::uint8_t> rom(Mcu::kRomSize, 0x9d);
  put(rom, kCode, code);
  put(rom, 0x1ff6, {0x13, 0x00});
  put(rom, 0x1ff8, {0x12, 0x00});
  put(rom, 0x1ffc, {0x11, 0x00});
  put(rom, 0x1ffe, {0x10, 0x00});
  return rom;
}
void run(Mcu& mcu, int instructions) {
  for (int i = 0; i < instructions; ++i) {
    mcu.step();
  }
}

} // namespace

TEST_CASE("The HC05 adds, subtracts and multiplies with its flags", "[m68hc05]") {
  Board board;
  // LDA #$8F; ADD #$91; ADC #$0F; SUB #$31; LDX #$20; MUL
  Mcu mcu(board, program({0xa6, 0x8f, 0xab, 0x91, 0xa9, 0x0f, 0xa0, 0x31, 0xae, 0x20, 0x42}));
  mcu.power_on();
  run(mcu, 2);
  CHECK(mcu.a() == 0x20);
  CHECK((mcu.flags() & 0x17) == 0x11); // half and carry
  run(mcu, 1);
  CHECK(mcu.a() == 0x30);
  CHECK((mcu.flags() & 0x17) == 0x10);
  run(mcu, 1);
  CHECK(mcu.a() == 0xff);
  CHECK((mcu.flags() & 0x07) == 0x05); // negative and borrow
  run(mcu, 2);
  CHECK(mcu.x() == 0x1f);
  CHECK(mcu.a() == 0xe0);
  CHECK((mcu.flags() & 0x01) == 0);
  CHECK(board.cycles == 2 * 5 + 11);
}

TEST_CASE("The HC05 branches on bits, and calls and returns", "[m68hc05]") {
  Board board;
  // BSET 3,$90; BRSET 3,$90,+2; (skipped) LDA #1; JSR $1020; LDX #7   /   $1020: LDA #$55; RTS
  auto rom = program({0x16, 0x90, 0x06, 0x90, 0x02, 0xa6, 0x01, 0xcd, 0x10, 0x20, 0xae, 0x07});
  put(rom, 0x1020, {0xa6, 0x55, 0x81});
  Mcu mcu(board, rom);
  mcu.power_on();
  run(mcu, 3);
  CHECK(mcu.pc() == 0x1020);
  CHECK(mcu.sp() == 0xfd);
  run(mcu, 3);
  CHECK(mcu.a() == 0x55);
  CHECK(mcu.x() == 7);
  CHECK(mcu.sp() == 0xff);
  CHECK(mcu.ram()[0] == 0x08);
}

TEST_CASE("The HC05's ports mix their latches with the pins", "[m68hc05]") {
  Board board;
  board.pins[1] = 0xa5;
  // LDA #$0F; STA $05 (direction B); LDA #$33; STA $01; LDA $01
  Mcu mcu(board, program({0xa6, 0x0f, 0xb7, 0x05, 0xa6, 0x33, 0xb7, 0x01, 0xb6, 0x01}));
  mcu.power_on();
  run(mcu, 5);
  CHECK(mcu.a() == 0xa3);
  CHECK(board.out[1] == 0x33);
  CHECK(board.direction[1] == 0x0f);
}

TEST_CASE("The HC05's timer interrupts at the speed set, and WAIT waits for it", "[m68hc05]") {
  Board board;
  // LDA #3; STA $07; LDA #$20; STA $08; WAIT; LDX #1   /   $1200: BCLR 7,$08; INCA; RTI
  auto rom = program({0xa6, 0x03, 0xb7, 0x07, 0xa6, 0x20, 0xb7, 0x08, 0x8f, 0xae, 0x01});
  put(rom, 0x1200, {0x1f, 0x08, 0xb6, 0x90, 0x4c, 0xb7, 0x90, 0x80});
  Mcu mcu(board, rom);
  mcu.power_on();
  while (mcu.x() == 0) {
    mcu.step();
    REQUIRE(board.cycles < 2000);
  }
  CHECK(mcu.ram()[0] == 1);
  CHECK(board.cycles > 512);
  CHECK(board.cycles < 512 + 60);
}

TEST_CASE("The HC05's one-second flag interrupts, and its state replays", "[m68hc05]") {
  Board board;
  // LDA #$10; STA $12; CLI; BRA *   /   $1300: LDA #$10; STA $12; INC $91; RTI
  auto rom = program({0xa6, 0x10, 0xb7, 0x12, 0x9a, 0x20, 0xfe});
  put(rom, 0x1300, {0xa6, 0x10, 0xb7, 0x12, 0x3c, 0x91, 0x80});
  Mcu mcu(board, rom);
  mcu.power_on();
  run(mcu, 10);
  CHECK(mcu.ram()[1] == 0);
  mcu.tick_second();
  run(mcu, 10);
  CHECK(mcu.ram()[1] == 1);
  CHECK(mcu.pc() == kCode + 5);
}
