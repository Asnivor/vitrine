// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/ym3802/ym3802.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

namespace vitrine::devices {
namespace {

// Times in microseconds.
struct Bench {
  Ym3802 chip{1'000'000};
  std::int64_t clock = 0;

  Bench() { chip.reset(0); }
  // `reg` as the book numbers them: the group, then the register.
  void write(int reg, int value) {
    chip.write(1, static_cast<std::uint8_t>(reg / 10), clock);
    chip.write(reg % 10, static_cast<std::uint8_t>(value), clock);
  }
  int read(int reg) {
    chip.write(1, static_cast<std::uint8_t>(reg / 10), clock);
    return chip.read(reg % 10, clock);
  }
  void run(std::int64_t time) {
    clock += time;
    chip.run_to(clock);
  }
  std::vector<int> sent() {
    std::vector<int> result;
    for (const auto& byte : chip.sent()) {
      result.push_back(byte.value);
    }
    chip.sent().clear();
    return result;
  }
  void open() {
    write(44, 0x08); // 31,250 baud
    write(45, 0x00);
    write(55, 0x01);
  }
};

} // namespace

TEST_CASE("The YM3802 sends at MIDI's rate through its FIFO", "[devices][ym3802]") {
  Bench bench;
  CHECK(bench.read(54) == 0xC0);
  bench.open();
  bench.write(6, 0x40);
  for (int i = 0; i < 20; ++i) {
    bench.write(56, 0x40 + i);
  }
  // One is on its way and 16 wait; the rest had no room.
  CHECK(bench.read(54) == 0x01);
  bench.run(320);
  REQUIRE(bench.chip.sent().size() == 1);
  CHECK(bench.chip.sent()[0].clock == 320);
  CHECK(bench.read(54) == 0x41);
  CHECK_FALSE(bench.chip.interrupt());
  bench.run(320 * 15);
  CHECK(bench.chip.interrupt());
  CHECK(bench.read(54) == 0xC1);
  bench.run(320);
  CHECK(bench.read(54) == 0xC0);
  const auto sent = bench.sent();
  REQUIRE(sent.size() == 17);
  CHECK(sent.back() == 0x50);
  // Another byte takes the interrupt away until the FIFO is empty again, which is at once.
  bench.write(3, 0x40);
  CHECK_FALSE(bench.chip.interrupt());
  bench.write(56, 0x90);
  CHECK(bench.chip.interrupt());
}

TEST_CASE("The YM3802's general timer interrupts with its vector", "[devices][ym3802]") {
  Bench bench;
  CHECK(bench.read(0) == 0x10);
  bench.write(4, 0x9F);
  bench.write(6, 0x80);
  bench.write(66, 0x02);
  bench.write(84, 125);
  bench.write(85, 0x80); // 1 ms
  bench.run(999);
  CHECK_FALSE(bench.chip.interrupt());
  bench.run(1);
  CHECK(bench.chip.interrupt());
  CHECK(bench.chip.vector() == 0x8E);
  CHECK(bench.read(2) == 0x80);
  bench.write(3, 0x80);
  CHECK_FALSE(bench.chip.interrupt());
  CHECK(bench.chip.vector() == 0x90);
  bench.run(1000);
  CHECK(bench.chip.interrupt());
}

TEST_CASE("The YM3802's MIDI clock drives its counters", "[devices][ym3802]") {
  Bench bench;
  bench.open();
  bench.write(66, 0x02);
  bench.write(14, 0x13); // the timer's clocks, sent out as well
  bench.write(67, 0x80 | 3);
  bench.write(75, 0x10 | 4);
  bench.write(76, 6);
  bench.write(77, 0);
  bench.write(75, 0x20 | 4);
  bench.write(86, 125);
  bench.write(87, 0x80);
  bench.write(15, 0x80 | 0x38 | 2); // start all three, and the instruments
  bench.write(6, 0x02 | 0x04);
  // Four counts to a clock: the sixth is half-way through the second.
  bench.run(1499);
  CHECK_FALSE(bench.chip.interrupt());
  bench.run(1);
  CHECK(bench.read(2) == 0x04);
  CHECK(bench.read(74) == 6);
  bench.write(6, 0x02);
  bench.write(3, 0x04);
  bench.run(1500);
  CHECK(bench.read(2) == 0x02); // the click counter's third clock
  bench.run(400);
  CHECK(bench.sent() == std::vector{0xFA, 0xF8, 0xF8, 0xF8});
}

TEST_CASE("The YM3802 keeps an idle line alive", "[devices][ym3802]") {
  Bench bench;
  bench.open();
  bench.write(14, 0x20);
  bench.write(56, 0x80);
  bench.run(1'000'000);
  const auto sent = bench.sent();
  REQUIRE(sent.size() == 4);
  CHECK(sent[1] == 0xFE);
  CHECK((bench.read(54) & 0x04) != 0);
  bench.chip.write(1, 0x80, bench.clock); // reset
  bench.run(1'000'000);
  CHECK(bench.sent().empty());
}

} // namespace vitrine::devices
