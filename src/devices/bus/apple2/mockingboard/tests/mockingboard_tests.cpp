// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/bus/apple2/mockingboard/mockingboard.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdlib>

using namespace vitrine::devices;

namespace {

constexpr int kFrame = 20'000;

struct Card {
  Mockingboard board{1'000'000, 1'000'000};
  StereoSynth synth;

  Card() { synth.set_rates(1'000'000, 44'100); }

  void write(int offset, int value) {
    board.begin_cycle();
    board.write(static_cast<std::uint8_t>(offset), static_cast<std::uint8_t>(value), synth, 0);
    board.end_cycle();
  }
  // As the card's own programs do it.
  void start(int base) {
    write(base + 3, 0xFF);
    write(base + 2, 0x07);
    write(base, 0);
    write(base, 4);
  }
  void set(int base, int reg, int value) {
    write(base + 1, reg);
    write(base, 7);
    write(base, 4);
    write(base + 1, value);
    write(base, 6);
    write(base, 4);
  }
  int get(int base, int reg) {
    write(base + 1, reg);
    write(base, 7);
    write(base, 4);
    write(base + 3, 0);
    write(base, 5);
    const int value = board.read(static_cast<std::uint8_t>(base + 1));
    write(base, 4);
    write(base + 3, 0xFF);
    return value;
  }
};

} // namespace

TEST_CASE("Mockingboard: a timer counts down and interrupts", "[mockingboard]") {
  Card card;
  card.write(0x8E, 0xC0); // the second 6522's timer 1
  card.write(0x84, 100);
  card.write(0x85, 0);
  CHECK_FALSE(card.board.irq());
  int cycles = 0;
  while (!card.board.irq() && cycles < 200) {
    card.board.begin_cycle();
    card.board.end_cycle();
    ++cycles;
  }
  CHECK(cycles >= 100);
  CHECK(cycles <= 103);
  CHECK((card.board.peek(0x8D) & 0xC0) == 0xC0);
  CHECK((card.board.peek(0x0D) & 0x80) == 0);
  static_cast<void>(card.board.read(0x84));
  CHECK_FALSE(card.board.irq());
}

TEST_CASE("Mockingboard: each 6522 reaches its own sound chip", "[mockingboard]") {
  Card card;
  card.start(0x00);
  card.start(0x80);
  card.set(0x00, 2, 0x55);
  card.set(0x80, 2, 0xAA);
  card.set(0x00, 0x12, 0x11); // no such register
  CHECK(card.board.chip(0).registers()[2] == 0x55);
  CHECK(card.board.chip(1).registers()[2] == 0xAA);
  CHECK(card.get(0x00, 2) == 0x55);
  CHECK(card.get(0x80, 2) == 0xAA);
  CHECK(card.get(0x00, 0x12) == 0xFF);
  card.write(0x00, 0); // /RESET
  CHECK(card.board.chip(0).registers()[2] == 0);
  CHECK(card.board.chip(1).registers()[2] == 0xAA);
}

TEST_CASE("Mockingboard: the first chip is on the left and the second on the right", "[mockingboard]") {
  for (const int side : {0, 1}) {
    Card card;
    const int base = side * 0x80;
    card.start(base);
    card.set(base, 0, 60);
    card.set(base, 7, 0x3E);
    card.set(base, 8, 15);
    long long level[2] = {0, 0};
    for (int frame = 0; frame < 5; ++frame) {
      card.board.end_frame(card.synth, kFrame);
      const auto samples = card.synth.end_frame(kFrame);
      for (std::size_t i = 0; i < samples.size(); ++i) {
        level[i & 1] += std::abs(samples[i]);
      }
    }
    CHECK(level[side] > 100'000);
    CHECK(level[1 - side] == 0);
  }
}
