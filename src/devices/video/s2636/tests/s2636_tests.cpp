// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The 2636: its frame, the objects and their copies, the grid's widths, the digits, collisions, interrupts and tone.

#include "devices/video/s2636/s2636.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <vector>

namespace {

using vitrine::devices::S2636;

constexpr int kWhite = 7;

struct Bench {
  S2636 pvi;
  Bench() {
    pvi.reset();
    put(0xC6, {0x08});       // the grid on, all black
    put(0xC8, {0xFF, 0xFF}); // no digits
    for (const int object : {0x00, 0x10, 0x20, 0x40}) {
      put(object + 0x0A, {0xFE, 0xFE, 0xFE, 0xFE}); // no objects
    }
    pvi.tick(); // into the vertical reset
  }
  void put(int address, std::initializer_list<int> values) {
    for (const int value : values) {
      pvi.write(static_cast<std::uint8_t>(address++), static_cast<std::uint8_t>(value));
    }
  }
  // From one vertical reset to the next.
  void frame() {
    while (pvi.vertical_reset()) {
      pvi.tick();
    }
    while (!pvi.vertical_reset()) {
      pvi.tick();
    }
  }
  [[nodiscard]] int dot(int x, int line) const {
    return pvi.picture()[static_cast<std::size_t>(line * S2636::kWidth + x)];
  }
  // The lines in which column x has something.
  [[nodiscard]] std::vector<int> lines(int x) const {
    std::vector<int> found;
    for (int line = 0; line < S2636::kHeight; ++line) {
      if (dot(x, line) != 0) {
        found.push_back(line);
      }
    }
    return found;
  }
  [[nodiscard]] int width_at(int x, int line) const {
    int width = 0;
    while (x + width < S2636::kWidth && dot(x + width, line) != 0) {
      ++width;
    }
    return width;
  }
};

} // namespace

TEST_CASE("2636: 312 lines of 227 clocks, 43 of them the vertical reset", "[s2636]") {
  Bench bench;
  int in_reset = 0;
  int lines = 0;
  for (int clock = 0; clock < S2636::kFrameClocks; ++clock) {
    in_reset += bench.pvi.vertical_reset() ? 1 : 0;
    lines += bench.pvi.tick() ? 1 : 0;
  }
  CHECK(lines == 312);
  CHECK(in_reset == 43 * 227);
}

TEST_CASE("2636: an object, its size and its copies", "[s2636]") {
  Bench bench;
  bench.put(0x00, {0x81, 0, 0, 0, 0, 0, 0, 0, 0, 0x80, 20, 30, 40, 9});
  bench.frame();
  CHECK(bench.dot(21, 41) == kWhite);
  CHECK(bench.dot(28, 41) == kWhite);
  CHECK(bench.width_at(21, 41) == 1);
  CHECK(bench.lines(21) == std::vector<int>{41, 50});
  // The copies come ten lines after the one before, at their own place across
  const auto copies = bench.lines(31);
  REQUIRE(copies.size() >= 4);
  CHECK(copies[0] == 61);
  CHECK(copies[1] == 70);
  CHECK(copies[2] == 81);

  bench.put(0xC0, {0x02}); // four times the size
  bench.frame();
  CHECK(bench.width_at(21, 41) == 4);
  CHECK(bench.dot(49, 44) == kWhite);
  CHECK(bench.lines(21).size() == 8);

  bench.put(0x0D, {0xFF}); // each against the last
  bench.put(0xC0, {0x00});
  bench.frame();
  CHECK(bench.lines(31)[0] == 51);
  CHECK(bench.lines(31)[2] == 61);
  bench.put(0x0D, {0xFE}); // none
  bench.frame();
  CHECK(bench.lines(31).empty());
}

TEST_CASE("2636: the grid's dots and bars, and their widths", "[s2636]") {
  Bench bench;
  bench.put(0xC6, {0x78});
  bench.put(0x80, {0x80, 0x00, 0x00, 0x01}); // the dots' first column, the bars' last
  bench.frame();
  CHECK(bench.lines(32) == std::vector<int>{20, 21});
  CHECK(bench.lines(32 + 120).size() == 18);
  CHECK(bench.width_at(32, 20) == 1);
  bench.put(0xA8, {0x03}); // the first band's dots and the upper half of its bars
  bench.frame();
  CHECK(bench.width_at(32, 20) == 8);
  CHECK(bench.width_at(152, 22) == 8);
  CHECK(bench.width_at(152, 30) == 8);
  CHECK(bench.width_at(152, 31) == 1);
  bench.put(0xA8, {0xC0});
  bench.frame();
  CHECK(bench.width_at(152, 31) == 4);
  bench.put(0xA8, {0x40});
  bench.frame();
  CHECK(bench.width_at(152, 31) == 2);
}

TEST_CASE("2636: the digits, in two pairs or one group, above or below", "[s2636]") {
  Bench bench;
  bench.put(0xC8, {0x81, 0x7A});
  bench.frame();
  CHECK(bench.width_at(60, 20) == 12);
  CHECK(bench.width_at(60, 24) == 4);
  CHECK(bench.width_at(76, 20) == 0);
  CHECK(bench.width_at(84, 20) == 4); // the 1 is at the right
  CHECK(bench.width_at(108, 20) == 12);
  CHECK(bench.lines(68).size() == 20);
  CHECK(bench.lines(124).empty()); // A is a space
  bench.put(0xC3, {0x03});
  bench.frame();
  CHECK(bench.width_at(92, 200) == 12);
  CHECK(bench.width_at(60, 20) == 0);
}

TEST_CASE("2636: colours, and the circuit that turns the ground's over", "[s2636]") {
  Bench bench;
  bench.put(0x00, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 9, 0, 9, 0xFE});
  bench.put(0xC1, {0x18}); // red: green and blue are off
  bench.put(0xC6, {0x4A}); // a red grid on a green ground
  bench.put(0x80, {0x80});
  bench.put(0xC8, {0x8F});
  bench.frame();
  CHECK(bench.dot(10, 10) == 4);
  CHECK(bench.dot(32, 20) == 4);
  CHECK(bench.dot(33, 20) == 2);
  CHECK(bench.dot(60, 20) == 3); // digits have what the grid has not
  bench.pvi.set_plain(true);
  bench.frame();
  CHECK(bench.dot(10, 10) == 4);
  CHECK(bench.dot(32, 20) == 3);
  CHECK(bench.dot(33, 20) == 5);
  CHECK(bench.dot(60, 20) == 3);
}

TEST_CASE("2636: collisions and completions, which reading clears", "[s2636]") {
  Bench bench;
  for (const int object : {0x00, 0x20}) {
    bench.put(object, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 31, 0, 25, 0xFE});
  }
  bench.put(0x82, {0x80});
  bench.frame();
  CHECK(bench.pvi.peek(0xCB) == 0x50); // the vertical reset, 1 with 3
  CHECK(bench.pvi.peek(0xFA) == 0xAF); // 1 and 3 with the grid, and all complete; there four times over
  CHECK(bench.pvi.read(0xCA) == 0xAF);
  CHECK(bench.pvi.read(0xCA) == 0x00);
  while (bench.pvi.vertical_reset()) {
    bench.pvi.tick();
  }
  CHECK(bench.pvi.peek(0xCB) == 0x00);
}

TEST_CASE("2636: it interrupts for an object's end and for the vertical reset", "[s2636]") {
  Bench bench;
  CHECK(bench.pvi.interrupt());
  while (bench.pvi.vertical_reset()) {
    bench.pvi.tick();
  }
  CHECK_FALSE(bench.pvi.interrupt());
  bench.put(0x0A, {50});
  bench.put(0x0C, {100}); // read as the picture began: too late for this one
  bench.frame();
  CHECK(bench.pvi.acknowledge() == 3);
  CHECK_FALSE(bench.pvi.interrupt());
  int clocks = 0;
  while (bench.pvi.vertical_reset()) {
    bench.pvi.tick();
  }
  while (!bench.pvi.interrupt()) {
    bench.pvi.tick();
    ++clocks;
  }
  CHECK(clocks == 110 * S2636::kLineClocks + 59);
}

TEST_CASE("2636: the analogue inputs show in the vertical reset", "[s2636]") {
  Bench bench;
  bench.pvi.set_pot(0, 0x12);
  bench.pvi.set_pot(1, 0xE1);
  CHECK(bench.pvi.read(0xCC) == 0x00);
  bench.frame();
  CHECK(bench.pvi.read(0xCC) == 0x12);
  CHECK(bench.pvi.read(0xCD) == 0xE1);
}

TEST_CASE("2636: the tone's half wave is its register and one more lines", "[s2636]") {
  Bench bench;
  bench.put(0xC7, {4});
  int rises = 0;
  bool high = false;
  for (int clock = 0; clock < 1'000 * S2636::kLineClocks; ++clock) {
    bench.pvi.tick();
    rises += bench.pvi.sound() && !high ? 1 : 0;
    high = bench.pvi.sound();
  }
  CHECK(rises == 100);
  bench.put(0xC7, {0});
  bench.frame();
  CHECK(bench.pvi.sound_off());
}
