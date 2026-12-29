// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The 2637: its frame, characters and blocks, the two ways of colouring, objects, collisions, inputs and sound.

#include "devices/video/s2637/s2637.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>

namespace {

using vitrine::devices::S2637;

constexpr int kWhite = 0;
constexpr int kGreen = 3;
constexpr int kRed = 5;
constexpr int kBlack = 7;
constexpr int kTop = 20; // the first row's line

struct Bench {
  S2637 uvi;
  explicit Bench(bool pal = false) : uvi(pal) {
    uvi.reset();
    put(0xFC, {0xFF - kTop});
    put(0x1F8, {0x40, 0x80 | kBlack, 0xFF, 0xFF}); // 26 rows of 8 lines on black; short objects, all black
    uvi.tick();                                    // into the vertical reset
  }
  void put(int address, std::initializer_list<int> values) {
    for (const int value : values) {
      uvi.write(static_cast<std::uint16_t>(address++), static_cast<std::uint8_t>(value));
    }
  }
  // From one vertical reset to the next.
  void frame() {
    while (uvi.vertical_reset()) {
      uvi.tick();
    }
    while (!uvi.vertical_reset()) {
      uvi.tick();
    }
  }
  void line() {
    while (!uvi.tick()) {
    }
  }
  [[nodiscard]] int dot(int x, int line) const {
    return uvi.picture()[static_cast<std::size_t>(line * S2637::kWidth + x)];
  }
  // Of the characters' area.
  [[nodiscard]] int at(int x, int y) const { return dot(S2637::kLeft + x, kTop + y); }
};

} // namespace

TEST_CASE("2637: the lines of the two sync generators", "[s2637]") {
  for (const bool pal : {false, true}) {
    Bench bench(pal);
    int in_reset = 0;
    int lines = 0;
    for (int clock = 0; clock < S2637::kLineClocks * (pal ? 312 : 262); ++clock) {
      in_reset += bench.uvi.vertical_reset() ? 1 : 0;
      lines += bench.uvi.tick() ? 1 : 0;
    }
    CHECK(lines == (pal ? 312 : 262));
    CHECK(in_reset == (pal ? 43 : 20) * S2637::kLineClocks);
  }
}

TEST_CASE("2637: characters, their rows and their colours", "[s2637]") {
  Bench bench;
  bench.put(0x00, {0x03, 0xC3});  // a white block and a blue one
  bench.put(0x210, {0x43});       // and a cyan one in the fifteenth row
  bench.put(0x1A0, {0x80, 0x01}); // the program's own
  bench.put(0x10, {0x3C});
  bench.frame();
  CHECK(bench.at(0, 0) == kWhite);
  CHECK(bench.at(7, 7) == kWhite);
  CHECK(bench.at(8, 0) == 6);
  CHECK(bench.at(16, 0) == kBlack);
  CHECK(bench.at(0, -1) == kBlack);
  CHECK(bench.at(0, 8) == kWhite);
  CHECK(bench.at(1, 8) == kBlack);
  CHECK(bench.at(7, 9) == kWhite);
  CHECK(bench.at(0, 14 * 8) == 2);

  bench.put(0x1F8, {0x00, 0x08 | kBlack}); // tall rows, and the other four colours
  bench.put(0xFE, {0x60});                 // three dots to the right
  bench.frame();
  CHECK(bench.at(2, 0) == kBlack);
  CHECK(bench.at(3, 15) == 1);
  CHECK(bench.at(3, 16) == 1);
  CHECK(bench.at(3, 18) == kBlack);
  CHECK(bench.at(10, 19) == 1);
}

TEST_CASE("2637: blocks, and two grounds", "[s2637]") {
  Bench bench;
  bench.put(0x00, {0xC0, 0x01, 0x20});
  bench.put(0x10, {0x40, 0x00});
  bench.frame();
  CHECK(bench.at(8 + 5, 0) == kBlack);
  CHECK(bench.at(8 + 6, 3) == kWhite);
  CHECK(bench.at(8 + 6, 4) == kBlack);
  CHECK(bench.at(16 + 2, 4) == kWhite);
  CHECK(bench.at(16 + 3, 7) == kBlack);

  bench.put(0xFD, {0x80});
  bench.put(0x1F8, {0x40 | (kGreen << 3) | kRed, 0x80 | (kWhite << 3) | kBlack});
  bench.put(0x00, {0x03, 0x43, 0x00, 0x80});
  bench.frame();
  CHECK(bench.at(0, 0) == kGreen);
  CHECK(bench.at(8, 0) == kWhite);
  CHECK(bench.at(16, 0) == kRed);
  CHECK(bench.at(24, 0) == kBlack);
  CHECK(bench.at(-1, 0) == kBlack);
}

TEST_CASE("2637: objects, what they meet, and the gates that turn the colours over", "[s2637]") {
  Bench bench;
  bench.put(0x180, {0x80, 0, 0, 0, 0, 0, 0, 0xFF});
  bench.put(0x188, {0x80});
  bench.put(0x1FA, {0xC0, 0xC0 | (6 << 3) | 5}); // blue and red
  bench.put(0xF0, {0xFF - kTop + 1, 43, 0xFF - kTop + 1, 43});
  bench.put(0xF4, {0, 0, 0, 0});
  bench.frame();
  CHECK(bench.at(0, 0) == kBlack); // no light is in both
  CHECK(bench.at(0, 7) == 6);
  CHECK(bench.at(7, 7) == 6);
  CHECK(bench.uvi.read(0x1FD) == 0xFE);
  CHECK(bench.uvi.read(0x1FD) == 0xFF);
  CHECK(bench.uvi.read(0x1FC) == 0xFF);

  bench.put(0x00, {0x03});
  bench.put(0xF2, {0});
  bench.uvi.set_inverted(true);
  bench.frame();
  CHECK(bench.at(0, 0) == 1);
  CHECK(bench.at(1, 0) == kBlack);
  CHECK(bench.uvi.peek(0x1FC) == 0xFE);
  CHECK(bench.uvi.peek(0x1FD) == 0xFF);

  bench.put(0x1FB, {0x40});
  bench.frame();
  CHECK(bench.at(7, 14) == kBlack);
  CHECK(bench.at(7, 15) == kBlack);
}

TEST_CASE("2637: the fetches hold the processor and number the rows", "[s2637]") {
  Bench bench;
  while (bench.uvi.vertical_reset()) {
    CHECK_FALSE(bench.uvi.holds_bus());
    CHECK(bench.uvi.peek(0xFF) == 0xFD);
    bench.line();
  }
  CHECK(bench.uvi.holds_bus());
  CHECK(bench.uvi.peek(0xFF) == 0xFF);
  int held = 0;
  int line = 0;
  while (!bench.uvi.vertical_reset()) {
    held += bench.uvi.holds_bus() ? 1 : 0;
    if (line == kTop - 1) {
      CHECK(bench.uvi.holds_bus());
      CHECK(bench.uvi.peek(0xFF) == 0xF0);
    }
    if (line == kTop + 13 * 8) {
      CHECK(bench.uvi.peek(0xFF) == 0xF0);
    }
    bench.line();
    ++line;
  }
  CHECK(line == 242);
  CHECK(held == 27);
}

TEST_CASE("2637: the inputs, chosen for the next picture, are there in the vertical reset", "[s2637]") {
  Bench bench;
  bench.uvi.set_pots(0, 1, 2);
  bench.uvi.set_pots(1, 3, 4);
  bench.frame();
  CHECK(bench.uvi.read(0x1FE) == 1);
  CHECK(bench.uvi.read(0x1FF) == 2);
  bench.put(0x1F9, {0xC7});
  CHECK(bench.uvi.read(0x1FE) == 1);
  bench.frame();
  CHECK(bench.uvi.read(0x1FE) == 3);
  while (bench.uvi.vertical_reset()) {
    bench.line();
  }
  CHECK(bench.uvi.read(0x1FF) == 0xFF);
}

TEST_CASE("2637: the tone's pitch and volume, and the noise", "[s2637]") {
  Bench bench;
  const auto changes = [&bench](int lines) {
    int count = 0;
    int before = bench.uvi.level();
    for (int line = 0; line < lines; ++line) {
      bench.line();
      count += bench.uvi.level() != before ? 1 : 0;
      before = bench.uvi.level();
    }
    return count;
  };
  CHECK(changes(100) == 0);
  bench.put(0xFD, {9, 0x0F});
  CHECK(changes(1'000) == 100);
  bench.put(0xFE, {0x17});
  const int noise = changes(1'000);
  CHECK(noise > 20);
  CHECK(noise < 80);
  bench.put(0xFE, {0x07});
  CHECK(bench.uvi.level() == 0);
  bench.put(0xFD, {0, 0x0F});
  static_cast<void>(changes(20));
  CHECK(changes(100) == 0);
  CHECK(bench.uvi.level() == 0);
}
