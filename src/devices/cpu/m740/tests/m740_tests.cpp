// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/m740/m50740.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <initializer_list>
#include <memory>
#include <vector>

using namespace vitrine;

namespace {

struct Board {
  std::vector<std::uint8_t> rom = std::vector<std::uint8_t>(0x1000, 0xEA);
  std::array<std::uint8_t, 4> inputs{0xFF, 0xFF, 0xFF, 0xFF};
  std::array<std::uint8_t, 4> outputs{};
  int cycles = 0;
  devices::M50740<Board> mcu{*this};

  Board() {
    mcu.set_rom(rom);
    rom[0xFFE] = 0x00; // reset to $1000
    rom[0xFFF] = 0x10;
  }
  void program(std::size_t offset, std::initializer_list<int> bytes) {
    for (const int byte : bytes) {
      rom[offset++] = static_cast<std::uint8_t>(byte);
    }
  }
  void start() {
    mcu.reset();
    mcu.execute(); // the reset sequence
    cycles = 0;
  }
  void run(int instructions) {
    for (int count = 0; count < instructions; ++count) {
      mcu.execute();
    }
  }
  std::uint8_t ram(std::uint16_t address) { return mcu.read(address); }

  std::uint8_t mcu_port_in(int port) { return inputs[static_cast<std::size_t>(port)]; }
  void mcu_port_out(int port, std::uint8_t pins, std::uint8_t) { outputs[static_cast<std::size_t>(port)] = pins; }
  void mcu_cycle() { ++cycles; }
};

} // namespace

TEST_CASE("M740: the bit, immediate-store and nibble instructions", "[m740]") {
  Board board;
  board.program(0, {0x3C, 0x5A, 0x10,  // LDM #$5A,$10
                    0x82, 0x10,        // RRF $10
                    0x6F, 0x10,        // SEB 3,$10
                    0xBF, 0x10,        // CLB 5,$10
                    0x44, 0x10,        // COM $10
                    0xA9, 0x00,        // LDA #0
                    0xEB,              // SEB 7,A
                    0xE3, 0x02,        // BBS 7,A,+2
                    0xA9, 0x11,        // LDA #$11 (jumped over)
                    0x85, 0x11});      // STA $11
  board.start();
  board.run(1);
  CHECK(board.cycles == 4);
  board.run(1);
  CHECK(board.cycles == 4 + 8);
  CHECK(board.ram(0x10) == 0xA5);
  board.run(1);
  CHECK(board.ram(0x10) == 0xAD);
  board.run(1);
  CHECK(board.ram(0x10) == 0x8D);
  board.run(1);
  CHECK(board.ram(0x10) == 0x72);
  board.run(4);
  CHECK(board.ram(0x11) == 0x80);
}

TEST_CASE("M740: with T set the accumulator instructions work on the zero-page byte at X", "[m740]") {
  Board board;
  board.program(0, {0xA2, 0x20,        // LDX #$20
                    0xA9, 0x07,        // LDA #7
                    0x32,              // SET
                    0xA9, 0x19,        // LDA #$19 -> $20
                    0x18, 0xF8,        // CLC, SED
                    0x69, 0x28,        // ADC #$28 -> $20 = $47
                    0xD8, 0x12,        // CLD, CLT
                    0x85, 0x21});      // STA $21
  board.start();
  board.run(10);
  CHECK(board.ram(0x20) == 0x47);
  CHECK(board.ram(0x21) == 0x07);
}

TEST_CASE("M740: the special-page and indirect calls return after their operand", "[m740]") {
  Board board;
  board.program(0, {0xA2, 0x5F, 0x9A,  // LDX #$5F, TXS
                    0xA2, 0x00,        // LDX #0
                    0x22, 0x80,        // JSR \$FF80
                    0x3C, 0x90, 0x30,  // LDM #$90,$30
                    0x3C, 0xFF, 0x31,  // LDM #$FF,$31
                    0x02, 0x30,        // JSR ($30)
                    0x86, 0x41});      // STX $41
  board.program(0xF80, {0xE8, 0x60});  // INX, RTS
  board.program(0xF90, {0xE8, 0x60});
  board.start();
  board.run(12);
  CHECK(board.ram(0x41) == 2);
}

TEST_CASE("M740: the ports read their latch where they drive and the pins elsewhere", "[m740]") {
  Board board;
  board.program(0, {0x3C, 0xF0, 0xE5,  // LDM #$F0,P2 direction
                    0x3C, 0xA5, 0xE4,  // LDM #$A5,P2
                    0xA5, 0xE4,        // LDA P2
                    0x85, 0x10});
  board.inputs[2] = 0x3C;
  board.mcu.set_pull_ups(2, 0x02);
  board.start();
  board.run(4);
  CHECK(board.ram(0x10) == 0xAC);
  CHECK(board.outputs[2] == 0xA2);
}

TEST_CASE("M740: timer 1 requests an interrupt every (prescaler + 1) x (latch + 1) counts", "[m740]") {
  Board board;
  board.program(0, {0xA2, 0x5F, 0x9A,  // LDX #$5F, TXS
                    0xA2, 0x00,        // LDX #0
                    0x3C, 0x03, 0xF9,  // prescaler 3
                    0x3C, 0x09, 0xFA,  // timer 1: 9
                    0x3C, 0x10, 0xFE,  // enable timer 1's interrupt
                    0x58,              // CLI
                    0x80, 0xFE});      // BRA self
  board.program(0x40, {0xE8,        // INX
                       0xBF, 0xFE,  // CLB 5,$FE: the request
                       0x86, 0x10,  // STX $10
                       0x40});      // RTI
  board.program(0xFF8, {0x40, 0x10});
  board.start();
  constexpr int kPeriod = 4 * 10 * 4;
  while (board.cycles < kPeriod * 20 + 80) {
    board.run(1);
  }
  CHECK(board.ram(0x10) == 20);
}

TEST_CASE("M740: a saved state continues identically", "[m740]") {
  Board board;
  board.program(0, {0x3C, 0x03, 0xF9, 0xE6, 0x10, 0xA5, 0xF9, 0x65, 0x10, 0x85, 0x11, 0x80, 0xF6});
  board.start();
  board.run(101);
  std::vector<std::byte> state;
  auto writer = emu::StateArchive::writer(state);
  board.mcu.sync_state(writer);
  board.run(77);
  const std::uint8_t expected = board.ram(0x11);
  auto reader = emu::StateArchive::reader(state);
  board.mcu.sync_state(reader);
  board.run(77);
  CHECK(board.ram(0x11) == expected);
}
