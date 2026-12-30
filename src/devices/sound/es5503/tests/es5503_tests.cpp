// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/es5503/es5503.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

using namespace vitrine;

namespace {

constexpr std::uint32_t kClock = 7'159'090;

struct Board {
  std::vector<std::uint8_t> memory = std::vector<std::uint8_t>(0x10000, 0x80);
  devices::Es5503 doc{kClock, 2};
  std::vector<std::int32_t> left, right;
  std::uint64_t now = 0;

  Board() {
    doc.set_memory(memory);
    doc.power_on();
    // A square wave in page 0, and a short table ending in a zero in page 1.
    for (std::size_t at = 0; at < 0x100; ++at) {
      memory[at] = at < 0x80 ? 0xC0 : 0x40;
      memory[0x100 + at] = at < 0x10 ? 0xC0 : 0x00;
    }
  }
  void run(std::uint64_t slots) {
    now += slots;
    doc.run_to(now, [&](std::uint64_t, std::span<const std::int32_t> levels) {
      left.push_back(levels[0]);
      right.push_back(levels[1]);
    });
  }
  void oscillator(int number, std::uint16_t frequency, std::uint8_t volume, std::uint8_t page, std::uint8_t control) {
    const auto reg = [&](int base, int value) {
      doc.write(static_cast<std::uint8_t>(base + number), static_cast<std::uint8_t>(value));
    };
    reg(0x00, frequency & 0xFF);
    reg(0x20, frequency >> 8);
    reg(0x40, volume);
    reg(0x80, page);
    reg(0xC0, 0x00); // 256 bytes, resolution 0: one step of the table is 512 of the accumulator
    reg(0xA0, control);
  }
};

} // namespace

TEST_CASE("ES5503: a round takes two slots more than the oscillators, and sets the pitch", "[es5503]") {
  Board board;
  board.doc.write(0xE1, 31 << 1);
  for (int number = 0; number < 32; ++number) {
    board.oscillator(number, 0, 0, 0, 0x01);
  }
  board.oscillator(0, 512, 0xFF, 0, 0x00); // one table step a round: 256 rounds a cycle
  board.run(34 * 2);
  board.left.clear();
  board.run(34 * 1025);
  REQUIRE(board.left.size() == 1025);
  int rises = 0;
  for (std::size_t at = 1; at < board.left.size(); ++at) {
    rises += board.left[at] > 0 && board.left[at - 1] < 0 ? 1 : 0;
  }
  CHECK(rises == 4);
  CHECK(board.left.front() == 0x40 * 65280);
}

TEST_CASE("ES5503: a one-shot oscillator stops, interrupts and reports its number", "[es5503]") {
  Board board;
  board.doc.write(0xE1, 7 << 1);
  for (int number = 0; number < 8; ++number) {
    board.oscillator(number, 0, 0, 0, 0x01);
  }
  board.run(20);
  board.doc.read(0xE0);
  board.oscillator(5, 512, 0x80, 0, 0x0A); // one-shot, interrupt enabled
  board.run(10 * 250);
  CHECK_FALSE(board.doc.irq());
  board.run(10 * 10);
  CHECK(board.doc.irq());
  CHECK((board.doc.peek(0xA5) & 1) == 1);
  CHECK(board.doc.read(0xE0) == ((5 << 1) | 0x41));
  CHECK_FALSE(board.doc.irq());
  CHECK((board.doc.read(0xE0) & 0x80) != 0);
}

TEST_CASE("ES5503: a zero sample stops an oscillator, and swap mode starts its partner", "[es5503]") {
  Board board;
  board.doc.write(0xE1, 7 << 1);
  for (int number = 0; number < 8; ++number) {
    board.oscillator(number, 0, 0, 0, 0x01);
  }
  board.run(20);
  board.oscillator(3, 512, 0x80, 0, 0x01 | 0x10);
  board.oscillator(2, 512, 0x80, 1, 0x06); // swap, from the table with a zero after 16 samples
  board.run(10 * 8);
  CHECK((board.doc.peek(0xA2) & 1) == 0);
  CHECK((board.doc.peek(0xA3) & 1) == 1);
  board.run(10 * 12);
  CHECK((board.doc.peek(0xA2) & 1) == 1);
  CHECK((board.doc.peek(0xA3) & 1) == 0);
  CHECK(board.doc.peek(0x62) == 0xC0);
  board.right.clear();
  board.run(10 * 4);
  CHECK(board.right.back() != 0); // the partner is on channel 1
  CHECK(board.left.back() == 0);
}

TEST_CASE("ES5503: a saved state continues identically", "[es5503]") {
  Board board;
  board.doc.write(0xE1, 15 << 1);
  for (int number = 0; number < 16; ++number) {
    board.oscillator(number, static_cast<std::uint16_t>(300 + number * 77), 0x90, 0,
                     static_cast<std::uint8_t>((number & 1) << 4));
  }
  board.run(5000);
  std::vector<std::byte> state;
  auto writer = emu::StateArchive::writer(state);
  board.doc.sync_state(writer);
  const std::uint64_t saved = board.now;
  board.left.clear();
  board.run(3000);
  const auto expected = board.left;
  auto reader = emu::StateArchive::reader(state);
  board.doc.sync_state(reader);
  board.now = saved;
  board.left.clear();
  board.run(3000);
  CHECK(board.left == expected);
}

TEST_CASE("ES5503: reset leaves the oscillator count at one and shows no interrupt", "[es5503]") {
  Board board;
  board.doc.write(0xE1, 31 << 1);
  CHECK(board.doc.read(0xE1) == 0xFF);
  board.doc.reset();
  CHECK_FALSE(board.doc.irq());
  CHECK(board.doc.peek(0xE0) == 0xC1);
  CHECK(board.doc.read(0xE1) == 0xC1);
  CHECK(board.doc.peek(0xE2) == 0x80);
}

TEST_CASE("ES5503: frequency, volume, page, control and table fields keep separate registers", "[es5503]") {
  Board board;
  board.doc.write(0x00, 0x34);
  board.doc.write(0x20, 0x12);
  board.doc.write(0x40, 0xA8);
  board.doc.write(0x85, 0xAB);
  board.doc.write(0xA5, 0x0A);
  board.doc.write(0xC5, 0x6B);
  CHECK(board.doc.peek(0x00) == 0x34);
  CHECK(board.doc.peek(0x20) == 0x12);
  CHECK(board.doc.peek(0x40) == 0xA8);
  CHECK(board.doc.peek(0x85) == 0xAB);
  CHECK(board.doc.peek(0xA5) == 0x0A);
  // 0x40 selects the high table bit, table size 5 and resolution 3.
  CHECK(board.doc.peek(0xC5) == 0xEB);
}
