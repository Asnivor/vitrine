// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/sh1/sh7021.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <vector>

using vitrine::emu::StateArchive;

namespace {

// 32K inside, and outside 64K wherever there is no chip of its own, each access of which takes three clocks.
struct Board {
  using Cpu = vitrine::devices::Sh7021<Board>;
  static constexpr std::uint32_t kStart = 0x400;
  static constexpr std::uint32_t kStack = 0x0F000400;

  explicit Board(std::initializer_list<std::uint16_t> program) {
    put(rom, 0, kStart);
    put(rom, 4, kStack);
    std::uint32_t address = kStart;
    for (const std::uint16_t word : program) {
      rom[address] = static_cast<std::uint8_t>(word >> 8);
      rom[address + 1] = static_cast<std::uint8_t>(word);
      address += 2;
    }
  }
  static void put(std::vector<std::uint8_t>& memory, std::uint32_t address, std::uint32_t value) {
    for (std::uint32_t index = 0; index < 4; ++index) {
      memory[address + index] = static_cast<std::uint8_t>(value >> ((3 - index) * 8));
    }
  }
  [[nodiscard]] bool at(std::uint32_t offset) const { return cpu.at_instruction() && cpu.next() == kStart + offset; }
  void run(std::uint32_t offset) {
    constexpr int kMost = 4000;
    for (int count = 0; count < kMost && !at(offset); ++count) {
      cpu.step();
    }
    REQUIRE(at(offset));
  }

  [[nodiscard]] std::uint32_t sh7021_read(std::uint32_t address, int bytes) const {
    const std::uint32_t first = outside[address & 0xFFFF];
    return bytes == 1 ? first : first << 8 | outside[(address + 1) & 0xFFFF];
  }
  void sh7021_write(std::uint32_t address, std::uint32_t value, int bytes) {
    for (int index = bytes; index-- > 0; ++address) {
      outside[address & 0xFFFF] = static_cast<std::uint8_t>(value >> (index * 8));
    }
  }
  static int sh7021_clocks(std::uint32_t /*address*/, int /*bytes*/, bool /*writes*/) { return 3; }
  static std::uint16_t sh7021_pins(int /*port*/) { return 0xFFFF; }
  static void sh7021_sent(int /*line*/, std::uint8_t /*value*/, std::int64_t /*time*/) {}
  void sh7021_alarm(std::int64_t time) { cpu.pulse_pin(12, time); }

  std::vector<std::uint8_t> rom = std::vector<std::uint8_t>(Cpu::kRomSize);
  std::vector<std::uint8_t> outside = std::vector<std::uint8_t>(0x10000);
  Cpu cpu{*this, rom};
};

} // namespace

TEST_CASE("SH-1: what came with the SH-2 isn't an instruction yet", "[sh1]") {
  Board board({0xE105, 0xA001, 0x7102, 0x7164, 0x4110, 0xAFFD, 0x0009});
  constexpr std::uint32_t kHandler = 0x600;
  constexpr std::uint32_t kIllegal = 4;
  Board::put(board.rom, kIllegal * 4, kHandler);
  board.cpu.power_on(0);
  board.run(kHandler - Board::kStart);
  CHECK(board.cpu.reg(1) == 7);
  CHECK(board.cpu.reg(15) == Board::kStack - 8);
  CHECK(board.cpu.ram()[0x3FA] == 0x04); // DT's own address
  CHECK(board.cpu.ram()[0x3FB] == 0x08);
}

TEST_CASE("SH-1: a loop inside takes four clocks, one outside waits for its instructions", "[sh1]") {
  Board board({0x0009, 0xAFFD, 0x0009});
  board.cpu.power_on(0);
  const auto loop = [&board] {
    for (int count = 0; count < 30; ++count) {
      board.cpu.step();
    }
    const std::int64_t start = board.cpu.time();
    for (int count = 0; count < 300; ++count) {
      board.cpu.step();
    }
    return board.cpu.time() - start;
  };
  CHECK(loop() == 400); // 100 times, and one that the jump adds
  board.outside.assign({0x00, 0x09, 0xAF, 0xFD, 0x00, 0x09});
  board.outside.resize(0x10000);
  board.cpu.go_to(0x0E000000);
  CHECK(loop() == 1000);
}

TEST_CASE("SH-1: a timer's interrupts come evenly", "[sh1]") {
  Board board({0xDE0C, 0x9014, 0x81E5, 0xE020, 0x80E4, 0xE001, 0x80E6, 0xD10A, 0x900E, 0x2101, 0xD109,
               0xE001, 0x2100, 0xE000, 0x400E, 0xAFFE, 0x0009, 0x7C01, 0x84E7, 0xE000, 0x80E7, 0x002B,
               0x0009, 0x03E7, 0x0080, 0x0000, 0x05FF, 0xFF00, 0x05FF, 0xFF88, 0x05FF, 0xFF00});
  constexpr std::uint32_t kCame = 0x22;
  constexpr std::uint32_t kVector = 80;
  constexpr int kPeriod = 1000;
  Board::put(board.rom, kVector * 4, Board::kStart + kCame);
  board.cpu.power_on(0);
  board.run(0x1E);
  const std::int64_t start = board.cpu.time();
  while (board.cpu.time() < start + 10 * kPeriod + 50) {
    board.cpu.step();
  }
  CHECK(board.cpu.reg(12) == 10);
}

TEST_CASE("SH-1: DMA in a burst", "[sh1]") {
  Board board({0xDE0A, 0xD10B, 0x1E10, 0xD10B, 0x1E11, 0xE008, 0x81E5, 0xE001, 0x81E4, 0x9009,
               0x81E7, 0x0009, 0x0009, 0x0009, 0x0009, 0x0009, 0x0009, 0x85E7, 0xAFFE, 0x0009,
               0x5C19, 0x0000, 0x05FF, 0xFF40, 0x0A00, 0x1000, 0x0A00, 0x2000});
  for (std::uint32_t index = 0; index < 5; ++index) {
    Board::put(board.outside, 0x1000 + index * 4, 0x01020304 * (index + 1));
  }
  board.cpu.power_on(0);
  board.run(0x24);
  for (std::uint32_t index = 0; index < 16; ++index) {
    CHECK(board.outside[0x2000 + index] == board.outside[0x1000 + index]);
  }
  CHECK(board.outside[0x2010] == 0);
  CHECK(board.cpu.reg(0) == 0x5C1B); // it has ended
}

TEST_CASE("SH-1: a pin wakes it, and a state goes on the same", "[sh1]") {
  Board board({0xD107, 0x900B, 0x2101, 0xD107, 0x9009, 0x2101, 0xE000, 0x400E, 0x001B, 0xAFFD,
               0x0009, 0x7C01, 0x002B, 0x0009, 0x0100, 0x6000, 0x05FF, 0xFFC8, 0x05FF, 0xFF84});
  constexpr std::uint32_t kVector = 64;
  Board::put(board.rom, kVector * 4, Board::kStart + 0x16);
  board.cpu.power_on(0);
  for (int count = 0; count < 60; ++count) {
    board.cpu.step();
  }
  CHECK(board.cpu.asleep());
  CHECK(board.cpu.reg(12) == 0);
  board.cpu.set_alarm(board.cpu.time() + 100);

  std::vector<std::byte> saved;
  {
    StateArchive archive = StateArchive::writer(saved);
    board.cpu.sync_state(archive);
  }
  const auto go_on = [&board] {
    for (int count = 0; count < 100; ++count) {
      board.cpu.step();
    }
    return board.cpu.time();
  };
  const std::int64_t first = go_on();
  CHECK(board.cpu.reg(12) == 1);
  StateArchive archive = StateArchive::reader(saved);
  board.cpu.sync_state(archive);
  CHECK(board.cpu.reg(12) == 0);
  CHECK(go_on() == first);
  CHECK(board.cpu.reg(12) == 1);
}
