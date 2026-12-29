// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/gamemachine/voice.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

namespace {

using vitrine::cores::gamemachine::Voice;
using vitrine::cores::testing::TestMachine;

constexpr int kStepsASecond = 2'100'000 / Voice::kStepClocks;

// The notes begun in that many steps.
int rises(Voice& voice, int steps) {
  int count = 0;
  bool high = voice.step();
  for (int step = 1; step < steps; ++step) {
    const bool now = voice.step();
    count += now && !high ? 1 : 0;
    high = now;
  }
  return count;
}

} // namespace

TEST_CASE("Game Machine: the capacitors set the pitch", "[gamemachine]") {
  // 390K up to 4.06 V from its half, 240K down again: 0.615 megohm by the capacitance
  Voice voice;
  voice.set_port(0x08);
  const int one = rises(voice, kStepsASecond); // 1050 pF
  CHECK(one > 1500);
  CHECK(one < 1600);
  voice.set_port(0x7C);
  const int all = rises(voice, kStepsASecond); // 18.1 nF
  CHECK(all > 86);
  CHECK(all < 94);
  voice.set_port(0x7D);
  CHECK(rises(voice, kStepsASecond) == 0);
}

TEST_CASE("Game Machine: bit 7 raises the pitch, in a slide with the large capacitor", "[gamemachine]") {
  Voice voice;
  voice.set_port(0x0A);
  for (int second = 0; second < 5; ++second) { // until the capacitor is charged
    rises(voice, kStepsASecond);
  }
  constexpr int kTenth = kStepsASecond / 10;
  const int before = rises(voice, kTenth);
  voice.set_port(0x8A);
  const int first = rises(voice, kTenth);
  rises(voice, 2 * kStepsASecond);
  const int last = rises(voice, kTenth);
  CHECK(first > before);
  CHECK(last > first + 20);
  voice.set_port(0x08); // at once, without it
  CHECK(rises(voice, kTenth) <= before + 1);
}

TEST_CASE("Game Machine: the games start (local)", "[gamemachine]") {
  for (const char* game : {"1", "2", "3", "4", "0"}) {
    DYNAMIC_SECTION("The Game Machine, " << game) {
      TestMachine machine("gamemachine", "gamemach");
      machine.run(360); // it beeps its five numbers first
      const auto waiting = machine.picture();
      machine.press({game}, 8, 60);
      CHECK(machine.rows_changed(waiting) > 0);
    }
  }
  for (const char* game : {"Speedway", "Brain Drain", "Black Jack"}) {
    DYNAMIC_SECTION("4 in 1, " << game) {
      TestMachine machine("gamemachine", "v4in1eg");
      machine.run(120);
      const auto waiting = machine.picture();
      machine.press({game}, 8, 60);
      CHECK(machine.rows_changed(waiting) > 0);
      const auto playing = machine.picture();
      machine.press({"Calculator"}, 8, 60); // which is what it starts as
      CHECK(machine.rows_changed(playing) > 0);
    }
  }
}
