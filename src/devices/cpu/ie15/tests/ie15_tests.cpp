// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/ie15/ie15.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <initializer_list>

namespace {

using vitrine::devices::Ie15;

struct Board {
  std::array<std::uint8_t, 0x1000> program{};
  std::array<std::uint8_t, 16> out{};
  std::array<bool, 8> flags{};

  std::uint8_t fetch(std::uint16_t address) const { return program[address]; }
  std::uint8_t input(int port) const { return static_cast<std::uint8_t>(0x40 + port); }
  void output(int port, std::uint8_t value) { out[static_cast<std::size_t>(port)] = value; }
  bool flag(int number) const { return flags[static_cast<std::size_t>(number)]; }
  void set_flag(int number, bool on) { flags[static_cast<std::size_t>(number)] = on; }
};

struct Machine {
  Board board;
  Ie15<Board> cpu{board};

  Machine(std::initializer_list<std::uint8_t> code, int steps) {
    std::ranges::copy(code, board.program.begin());
    cpu.reset();
    for (int step = 0; step < steps; ++step) {
      cpu.step();
    }
  }
};

} // namespace

TEST_CASE("The 15IE's processor adds and sets its carry", "[ie15]") {
  const Machine machine({0x21, 0xF0, 0x30, 0x20, 0x01, 0xF3}, 4);
  CHECK(machine.cpu.accumulator() == 0x10);
  CHECK(machine.cpu.carry());
  CHECK(machine.board.out[3] == 0x10);
}

TEST_CASE("The 15IE's processor skips an instruction with its second byte", "[ie15]") {
  // a register counted down from 0 skips a jump of two bytes
  const Machine two({0x20, 0x00, 0x40, 0x15, 0x55, 0x5F}, 3);
  CHECK(two.cpu.counter() == 6);
  // from 1 it doesn't
  const Machine none({0x20, 0x01, 0x40, 0x15, 0x55, 0x5F}, 3);
  CHECK(none.cpu.counter() == 0x556);
  // flag 0 is off: "skip if off" does, over one byte
  const Machine one({0x80, 0x5F, 0x5F}, 1);
  CHECK(one.cpu.counter() == 2);
}

TEST_CASE("The 15IE's processor returns through a register", "[ie15]") {
  // the page comes from where the instruction is
  Machine machine({0x11, 0x0F}, 1);
  CHECK(machine.cpu.counter() == 0x110);
  machine.board.program[0x110] = 0x22;
  machine.board.program[0x111] = 0x34;
  machine.board.program[0x112] = 0x72;
  machine.cpu.step();
  machine.cpu.step();
  CHECK(machine.cpu.counter() == 0x134);
}

TEST_CASE("The 15IE's processor has two banks of registers and reads ones from port 7", "[ie15]") {
  const Machine machine({0x30, 0x12, 0xE4, 0xFE, 0x67, 0xE4, 0xFF, 0xD4}, 7);
  CHECK(machine.cpu.accumulator() == 0x12);
  CHECK(machine.cpu.register_value(0, 4) == 0x12);
  CHECK(machine.cpu.register_value(1, 4) == 0xFF);
}
