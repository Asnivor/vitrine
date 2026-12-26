// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Gigatron's processor on programs of a few words: arithmetic, the addressing modes, the instruction after a jump.

#include "devices/cpu/gigatron/gigatron.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <initializer_list>
#include <utility>
#include <vector>

using vitrine::devices::GigatronCpu;

namespace {

constexpr int kLoad = 0, kOr = 2, kAdd = 4, kSubtract = 5, kStore = 6, kBranch = 7;
constexpr int kOperand = 0, kRam = 1, kAccumulator = 2, kInput = 3;
constexpr int kByOperand = 0, kPage = 2, kToX = 4, kToY = 5, kToOut = 6, kDots = 7;
constexpr int kIfNotZero = 3, kAlways = 7;

std::pair<int, int> word(int operation, int mode, int bus, int operand = 0) {
  return {operation << 5 | mode << 2 | bus, operand};
}

struct Machine {
  std::vector<std::uint8_t> rom = std::vector<std::uint8_t>(2 * GigatronCpu::kRomWords, 0);
  std::array<std::uint8_t, GigatronCpu::kRamSize> ram{};
  GigatronCpu cpu{rom, ram};

  Machine(std::initializer_list<std::pair<int, int>> program) {
    std::size_t at = 0;
    for (const auto& [instruction, operand] : program) {
      rom[at++] = static_cast<std::uint8_t>(instruction);
      rom[at++] = static_cast<std::uint8_t>(operand);
    }
    cpu.reset();
  }
  // The program's words, and one clock more for the fetch that comes first.
  void run(int words, std::uint8_t input = 0xFF) {
    for (int clock = 0; clock <= words; ++clock) {
      cpu.step(input);
    }
  }
};

} // namespace

TEST_CASE("Gigatron processor: loading, adding and storing", "[gigatron_cpu]") {
  Machine machine{word(kLoad, kByOperand, kOperand, 40),    word(kAdd, kByOperand, kOperand, 5),
                  word(kSubtract, kByOperand, kOperand, 3), word(kStore, kByOperand, kAccumulator, 0x10),
                  word(kLoad, kToY, kOperand, 0x12),        word(kLoad, kByOperand, kInput),
                  word(kStore, kPage, kAccumulator, 0x34),  word(kLoad, kToX, kRam, 0x10)};
  machine.run(8, 0x5A);
  CHECK(machine.ram[0x10] == 42);
  CHECK(machine.ram[0x1234] == 0x5A);
  CHECK(machine.cpu.x() == 42);
  CHECK(machine.cpu.y() == 0x12);
}

TEST_CASE("Gigatron processor: the instruction after a branch is done first", "[gigatron_cpu]") {
  // a count down from 3 in the accumulator, with the counting itself in the branch's shadow
  Machine machine{word(kLoad, kByOperand, kOperand, 3),         // 0
                  word(kStore, kByOperand, kAccumulator, 0x20), // 1: the loop
                  word(kBranch, kIfNotZero, kOperand, 1),       // 2
                  word(kSubtract, kByOperand, kOperand, 1),     // 3: done whether it branches or not
                  word(kStore, kByOperand, kAccumulator, 0x21), // 4
                  word(kBranch, kAlways, kOperand, 5),          // 5: stay here
                  word(kLoad, kByOperand, kAccumulator)};       // 6
  machine.run(40);
  CHECK(machine.ram[0x20] == 0);
  CHECK(machine.ram[0x21] == 0xFF); // the shadow took one more off
  CHECK(machine.cpu.pc() <= 7);
}

TEST_CASE("Gigatron processor: dots from a row of memory, and a jump through Y", "[gigatron_cpu]") {
  Machine machine{word(kLoad, kToY, kOperand, 0x08),
                  word(kLoad, kToX, kOperand, 0x00),
                  word(kLoad, kByOperand, kOperand, 0xC0),
                  word(kOr, kDots, kRam),
                  word(kOr, kDots, kRam),
                  word(kLoad, kToY, kOperand, 0x02),
                  word(kBranch, 0, kOperand, 0x00),
                  word(kLoad, kToOut, kOperand, 0x11)};
  machine.ram[0x0800] = 0x15;
  machine.ram[0x0801] = 0x2A;
  machine.run(4);
  CHECK(machine.cpu.out() == 0xD5);
  machine.run(0);
  CHECK(machine.cpu.out() == 0xEA);
  CHECK(machine.cpu.x() == 2);
  machine.run(3); // Y, the jump, and its shadow
  CHECK(machine.cpu.out() == 0x11);
  CHECK(machine.cpu.pc() == 0x0202); // the words at 0200 and 0201 are fetched already
}
