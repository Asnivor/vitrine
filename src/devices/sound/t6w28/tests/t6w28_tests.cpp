// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/t6w28/t6w28.h"

#include <catch2/catch_test_macros.hpp>

namespace {

using vitrine::devices::T6w28;

// The ticks between two rises on the left, or on the right.
int wave(T6w28& chip, bool right) {
  const auto high = [&] { return (right ? chip.level().right : chip.level().left) != 0; };
  constexpr int kEnough = 100000;
  int ticks = 0;
  const auto until = [&](bool wanted) {
    while (high() != wanted && ticks < kEnough) {
      chip.tick();
      ++ticks;
    }
  };
  until(false);
  until(true);
  ticks = 0;
  until(false);
  until(true);
  return ticks;
}

} // namespace

TEST_CASE("T6W28: a tone in one ear", "[t6w28]") {
  T6w28 chip;
  chip.power_on();
  chip.write_left(0x80 | 0x05);
  chip.write_left(0x10); // 105h
  chip.write_left(0x90);
  CHECK(wave(chip, false) == 2 * 0x105);
  CHECK(chip.level().left == T6w28::kLoudest);
  CHECK(chip.level().right == 0);
  chip.write_right(0x93);
  CHECK(chip.level().right == 3007);
}

TEST_CASE("T6W28: the right side sets the noise", "[t6w28]") {
  T6w28 chip;
  chip.power_on();
  chip.write_right(0xC0 | 0x02); // its own period of two
  chip.write_right(0x00);
  chip.write_right(0xE3); // one of fifteen, and by that period
  chip.write_right(0xF0);
  CHECK(wave(chip, true) == 15 * 4);
  chip.write_left(0xE0); // nothing on this side
  CHECK(wave(chip, true) == 15 * 4);
}

TEST_CASE("T6W28: white noise comes round after 32767 steps", "[t6w28]") {
  T6w28 chip;
  chip.power_on();
  chip.write_right(0xE4);
  chip.write_right(0xF0);
  constexpr int kStep = 32, kRound = 32767;
  int ones = 0;
  for (int step = 0; step < kRound; ++step) {
    for (int tick = 0; tick < kStep; ++tick) {
      chip.tick();
    }
    ones += chip.level().right != 0 ? 1 : 0;
  }
  CHECK((ones == kRound / 2 || ones == kRound / 2 + 1));
}
