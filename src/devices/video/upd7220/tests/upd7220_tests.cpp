// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/upd7220/upd7220.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <bit>
#include <cstddef>
#include <initializer_list>
#include <vector>

using vitrine::devices::Upd7220;

namespace {

struct Bench {
  std::vector<std::uint16_t> words = std::vector<std::uint16_t>(0x40000);
  int cycles = 0;
  Upd7220<Bench> gdc{*this};
  std::int64_t clock = 0;

  std::uint16_t gdc_read(std::uint32_t address) const { return words[address]; }
  void gdc_modify(std::uint32_t address, std::uint16_t data, std::uint16_t mask, int operation) {
    std::uint16_t& word = words[address];
    ++cycles;
    switch (operation) {
    case Upd7220<Bench>::kReplace:
      word = static_cast<std::uint16_t>((word & ~mask) | data);
      break;
    case Upd7220<Bench>::kComplement:
      word ^= data;
      break;
    case Upd7220<Bench>::kReset:
      word &= static_cast<std::uint16_t>(~data);
      break;
    default:
      word |= data;
      break;
    }
  }

  void send(int command, std::initializer_list<int> parameters = {}) {
    gdc.write_command(static_cast<std::uint8_t>(command));
    for (const int value : parameters) {
      gdc.write_parameter(static_cast<std::uint8_t>(value));
    }
    gdc.run_to(clock); // it takes what is in the FIFO at once
  }
  void run(std::int64_t clocks) {
    clock += clocks;
    gdc.run_to(clock);
  }
  // Graphics mode, 40 words a line, drawing at any time.
  void start(int mode = 0x06) {
    gdc.reset();
    send(0x0F, {mode, 0x26, 0x03, 0x11, 0x83, 0x07, 0x90, 0x65});
    send(0x47, {40});
    send(0x78, {0xFF, 0xFF});
    send(0x23);
    run(1);
  }
  void cursor(int x, int y) {
    const int address = y * 40 + x / 16;
    send(0x49, {address & 0xFF, address >> 8, x % 16 << 4});
  }
  void figure(int type, int direction, int dc, int d, int d2, int d1, int dm) {
    send(0x4C, {type << 3 | direction, dc & 0xFF, dc >> 8 & 0x3F, d & 0xFF, d >> 8 & 0x3F, d2 & 0xFF, d2 >> 8 & 0x3F,
                d1 & 0xFF, d1 >> 8 & 0x3F, dm & 0xFF, dm >> 8 & 0x3F});
  }
  [[nodiscard]] bool dot(int x, int y) const {
    return (words[static_cast<std::size_t>(y * 40 + x / 16)] >> (x % 16) & 1) != 0;
  }
  [[nodiscard]] int dots() const {
    int count = 0;
    for (std::size_t i = 0; i < 40 * 400; ++i) {
      count += std::popcount(words[i]);
    }
    return count;
  }
};

} // namespace

TEST_CASE("The uPD7220 takes its timing from SYNC", "[devices][upd7220]") {
  Bench bench;
  bench.start();
  const auto& timing = bench.gdc.timing();
  CHECK(timing.active_words == 40);
  CHECK(timing.active_lines == 400);
  CHECK(timing.words_per_line() == 53);
  CHECK(timing.lines_per_field() == 440);
  CHECK(bench.gdc.display_enabled());
  bench.send(0x0C);
  bench.run(1);
  CHECK_FALSE(bench.gdc.display_enabled());
}

TEST_CASE("The uPD7220 draws a line a dot at a time", "[devices][upd7220]") {
  Bench bench;
  bench.start();
  bench.cursor(100, 50);
  // 10 across and 4 down: the major axis is across, octant 1.
  bench.figure(1, 1, 10, 2 * 4 - 10, 2 * (4 - 10), 2 * 4, 0);
  bench.send(0x6C);
  bench.run(1);
  CHECK((bench.gdc.status() & bench.gdc.kDrawing) != 0);
  bench.run(5 * 4);
  CHECK(bench.cycles == 5);
  bench.run(6 * 4);
  CHECK(bench.dots() == 11);
  CHECK((bench.gdc.status() & bench.gdc.kDrawing) == 0);
  CHECK(bench.dot(100, 50));
  CHECK(bench.dot(105, 52));
  CHECK(bench.dot(110, 54));
}

TEST_CASE("The uPD7220 closes a rectangle", "[devices][upd7220]") {
  Bench bench;
  bench.start();
  bench.cursor(20, 10);
  bench.figure(8, 0, 3, 5, 8, -1, 0);
  bench.send(0x6C);
  bench.run(1000);
  CHECK(bench.dots() == 26);
  CHECK(bench.dot(20, 10));
  CHECK(bench.dot(20, 15));
  CHECK(bench.dot(28, 15));
  CHECK(bench.dot(28, 10));
  CHECK_FALSE(bench.dot(29, 10));
}

TEST_CASE("The uPD7220 draws an eighth of a circle", "[devices][upd7220]") {
  Bench bench;
  bench.start();
  bench.cursor(200, 100);
  constexpr int kRadius = 30;
  bench.figure(4, 2, 21, kRadius - 1, 2 * (kRadius - 1), -1, 0);
  bench.send(0x6C);
  bench.run(1000);
  CHECK(bench.dots() == 22);
  // From the bottom of a circle about (200, 70), towards the right.
  for (int x = 200; x <= 221; ++x) {
    bool found = false;
    for (int y = 60; y <= 101; ++y) {
      if (bench.dot(x, y)) {
        const int square = (x - 200) * (x - 200) + (y - 70) * (y - 70);
        found = square > (kRadius - 1) * (kRadius - 1) && square < (kRadius + 1) * (kRadius + 1);
      }
    }
    CHECK(found);
  }
}

TEST_CASE("The uPD7220 draws a character from its parameter RAM", "[devices][upd7220]") {
  Bench bench;
  bench.start();
  // An F, its bottom row in the last byte drawn from: the first row drawn is RA-15's.
  bench.send(0x78, {0x1F, 0x01, 0x01, 0x0F, 0x01, 0x01, 0x01, 0x00});
  bench.cursor(64, 40);
  bench.figure(2, 2, 7, 8, 8, -1, 0);
  bench.send(0x68);
  bench.run(1000);
  CHECK(bench.cycles == 64);
  CHECK(bench.dots() == 5 + 1 + 1 + 4 + 1 + 1 + 1);
  bench.words.assign(bench.words.size(), 0);
  bench.cycles = 0;
  bench.send(0x46, {0x01});
  bench.cursor(64, 40);
  bench.figure(2, 2, 7, 8, 8, -1, 0);
  bench.send(0x68);
  bench.run(2000);
  CHECK(bench.cycles == 256);
  CHECK(bench.dots() == 4 * 14);
}

TEST_CASE("The uPD7220 fills words and reads them back", "[devices][upd7220]") {
  Bench bench;
  bench.start();
  bench.cursor(0, 0);
  bench.send(0x4A, {0xFF, 0xFF});
  bench.send(0x4C, {2, 99, 0});
  bench.send(0x20, {0x34, 0x12});
  bench.run(10 * 4);
  CHECK(bench.words[8] == 0x1234);
  CHECK(bench.words[12] == 0);
  bench.run(400);
  CHECK(bench.words[99] == 0x1234);
  CHECK(bench.words[100] == 0);
  bench.cursor(0, 0);
  bench.send(0x4C, {2, 2, 0});
  bench.send(0xA0);
  bench.run(8);
  CHECK((bench.gdc.status() & bench.gdc.kDataReady) != 0);
  CHECK(bench.gdc.read_data() == 0x34);
  CHECK(bench.gdc.read_data() == 0x12);
  CHECK(bench.gdc.read_data() == 0x34);
  CHECK(bench.gdc.read_data() == 0x12);
  CHECK((bench.gdc.status() & bench.gdc.kDataReady) == 0);
}

TEST_CASE("The uPD7220's FIFO waits behind a figure", "[devices][upd7220]") {
  Bench bench;
  bench.start();
  bench.cursor(0, 0);
  bench.figure(0, 2, 500, 8, 8, -1, 0);
  bench.run(1);
  bench.send(0x6C);
  bench.run(1);
  for (int i = 0; i < 16; ++i) {
    CHECK((bench.gdc.status() & bench.gdc.kFifoFull) == 0);
    bench.gdc.write_command(0x6B);
  }
  CHECK((bench.gdc.status() & bench.gdc.kFifoFull) != 0);
  bench.run(501 * 4);
  CHECK((bench.gdc.status() & bench.gdc.kFifoEmpty) != 0);
}

TEST_CASE("The uPD7220's FIFO fills when the board gives it time over each entry", "[devices][upd7220]") {
  Bench bench;
  bench.start();
  bench.gdc.entry_clocks = 8;
  bench.run(100);
  for (int i = 0; i < 16; ++i) {
    bench.gdc.write_command(0x6B);
  }
  bench.run(7);
  CHECK((bench.gdc.status() & bench.gdc.kFifoFull) != 0);
  bench.run(8);
  CHECK((bench.gdc.status() & bench.gdc.kFifoFull) == 0);
  CHECK((bench.gdc.status() & bench.gdc.kFifoEmpty) == 0);
  bench.run(15 * 8);
  CHECK((bench.gdc.status() & bench.gdc.kFifoEmpty) != 0);
}

TEST_CASE("The uPD7220 can keep its drawing out of the picture", "[devices][upd7220]") {
  Bench bench;
  bench.start(0x16);
  bench.cursor(0, 0);
  bench.figure(0, 2, 99, 8, 8, -1, 0);
  bench.send(0x6C);
  bench.gdc.begin_line(bench.clock, false);
  bench.run(80);
  CHECK(bench.cycles == 0);
  bench.run(20);
  CHECK(bench.cycles == 5);
}

TEST_CASE("The uPD7220 shows its partitions from the next field", "[devices][upd7220]") {
  Bench bench;
  bench.start();
  bench.send(0x70, {0x00, 0x00, 0x20, 0x00, 0x00, 0x10, 0x00, 0x19});
  bench.send(0x4B, {0x01});
  bench.run(1);
  bench.gdc.begin_field();
  CHECK(bench.gdc.next_line().address == 0);
  const auto second = bench.gdc.next_line();
  CHECK(second.raster == 1);
  CHECK(bench.gdc.next_line().address == 0x1000);
  bench.gdc.next_line();
  CHECK(bench.gdc.next_line().address == 0x1000 + 40);
}

TEST_CASE("The uPD7220 gives rows to characters only, in its mixed mode", "[devices][upd7220]") {
  Bench bench;
  bench.start(0x04);
  bench.send(0x47, {80});
  bench.send(0x4B, {0x01, 0x00, 0x00}); // two lines to a row
  // two lines of characters from 0, then an image from 1000h
  bench.send(0x70, {0x00, 0x00, 0x20, 0x00, 0x00, 0x10, 0x00, 0x40 | 0x19});
  bench.gdc.begin_field();
  CHECK(bench.gdc.next_line().address == 0);
  const auto second = bench.gdc.next_line();
  CHECK(second.address == 0);
  CHECK(second.raster == 1);
  CHECK(bench.gdc.next_line().address == 0x1000);
  const auto fourth = bench.gdc.next_line();
  CHECK(fourth.address == 0x1000 + 40);
  CHECK(fourth.raster == 0);
}

TEST_CASE("A uPD7220's state can be taken in the middle of a figure", "[devices][upd7220]") {
  Bench bench;
  bench.start();
  bench.cursor(100, 50);
  bench.figure(4, 2, 40, 59, 118, -1, 0);
  bench.send(0x6C);
  bench.run(60);
  std::vector<std::byte> bytes;
  {
    vitrine::emu::StateArchive writer = vitrine::emu::StateArchive::writer(bytes);
    bench.gdc.sync_state(writer);
  }
  Bench other;
  other.words = bench.words;
  other.clock = bench.clock;
  {
    vitrine::emu::StateArchive reader = vitrine::emu::StateArchive::reader(bytes);
    other.gdc.sync_state(reader);
  }
  bench.run(1000);
  other.run(1000);
  CHECK(bench.words == other.words);
  CHECK(bench.dots() == 41);
}

TEST_CASE("The uPD7220 reset leaves the FIFO empty and display off", "[devices][upd7220]") {
  Bench bench;
  bench.gdc.reset();

  // RESET clears the FIFO and display state, but its parameter RAM remains at its power-on values.
  CHECK((bench.gdc.status() & bench.gdc.kFifoEmpty) != 0);
  CHECK((bench.gdc.status() & bench.gdc.kFifoFull) == 0);
  CHECK((bench.gdc.status() & bench.gdc.kDrawing) == 0);
  CHECK_FALSE(bench.gdc.display_enabled());

  bench.gdc.write_command(0x6B); // START
  bench.run(1);
  CHECK(bench.gdc.display_enabled());
  bench.gdc.write_command(0x0C); // BCTRL off
  bench.run(1);
  CHECK_FALSE(bench.gdc.display_enabled());
}

TEST_CASE("The uPD7220 FIFO rejects a seventeenth entry and unwinds in ring order", "[devices][upd7220]") {
  Bench bench;
  bench.gdc.reset();
  bench.gdc.entry_clocks = 1;

  for (int i = 0; i < 16; ++i) {
    bench.gdc.write_command(0x6B);
  }
  CHECK((bench.gdc.status() & bench.gdc.kFifoFull) != 0);

  bench.gdc.write_command(0x6B);
  bench.run(1);
  // The first START was processed, so 15 entries remain. It was not replaced by the seventeenth entry.
  CHECK((bench.gdc.status() & bench.gdc.kFifoFull) == 0);
  bench.run(15);
  CHECK((bench.gdc.status() & bench.gdc.kFifoEmpty) != 0);
  CHECK((bench.gdc.status() & bench.gdc.kFifoFull) == 0);
}

TEST_CASE("The uPD7220 CURD returns the cursor address and mask", "[devices][upd7220]") {
  Bench bench;
  bench.start();
  bench.send(0x49, {0x34, 0x12, 0x20});
  bench.send(0xE0);

  // Address 1234h and mask bit 2 are queued low byte, high byte, top bits, then the 16-bit mask.
  CHECK((bench.gdc.status() & bench.gdc.kDataReady) != 0);
  CHECK(bench.gdc.read_data() == 0x34);
  CHECK(bench.gdc.read_data() == 0x12);
  CHECK(bench.gdc.read_data() == 0x00);
  CHECK(bench.gdc.read_data() == 0x04);
  CHECK(bench.gdc.read_data() == 0x00);
  CHECK((bench.gdc.status() & bench.gdc.kDataReady) == 0);
}

TEST_CASE("The uPD7220 discards read data when a command arrives out of order", "[devices][upd7220]") {
  Bench bench;
  bench.start();
  bench.send(0x49, {0x34, 0x12, 0x20});
  bench.send(0xE0);
  REQUIRE((bench.gdc.status() & bench.gdc.kDataReady) != 0);

  bench.gdc.write_command(0x6C); // A command cancels and clears an active read FIFO.
  bench.run(1);
  CHECK((bench.gdc.status() & bench.gdc.kDataReady) == 0);
  CHECK((bench.gdc.status() & bench.gdc.kFifoEmpty) != 0);
  CHECK(bench.gdc.read_data() == 0xFF);
}

TEST_CASE("A uPD7220 FIFO state continues without losing queued entries", "[devices][upd7220]") {
  Bench bench;
  bench.gdc.reset();
  bench.gdc.entry_clocks = 8;
  bench.run(100);
  for (int i = 0; i < 16; ++i) {
    bench.gdc.write_command(0x6B);
  }
  REQUIRE((bench.gdc.status() & bench.gdc.kFifoFull) != 0);

  std::vector<std::byte> bytes;
  {
    vitrine::emu::StateArchive writer = vitrine::emu::StateArchive::writer(bytes);
    bench.gdc.sync_state(writer);
  }
  Bench other;
  other.gdc.entry_clocks = 8;
  other.clock = bench.clock;
  {
    vitrine::emu::StateArchive reader = vitrine::emu::StateArchive::reader(bytes);
    other.gdc.sync_state(reader);
  }

  bench.run(128);
  other.run(128);
  CHECK((bench.gdc.status() & bench.gdc.kFifoEmpty) != 0);
  CHECK(other.gdc.status() == bench.gdc.status());
  bench.run(16 * 8);
  other.run(16 * 8);
  CHECK((bench.gdc.status() & bench.gdc.kFifoEmpty) != 0);
  CHECK(other.gdc.status() == bench.gdc.status());
}
