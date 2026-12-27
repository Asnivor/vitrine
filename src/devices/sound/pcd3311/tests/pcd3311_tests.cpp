// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/pcd3311/pcd3311.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>

using vitrine::devices::Pcd3311;

namespace {

constexpr int kClock = 512'000;

int waves_in_a_second(Pcd3311& chip) {
  int waves = 0;
  int last = chip.level();
  for (int clock = 0; clock < kClock; ++clock) {
    chip.tick();
    const int level = chip.level();
    waves += last < 0 && level >= 0 ? 1 : 0;
    last = level;
  }
  return waves;
}

} // namespace

TEST_CASE("PCD3311: a code plays its tone until the next one", "[pcd3311]") {
  Pcd3311 chip(kClock);
  CHECK_FALSE(chip.sounding());
  CHECK(chip.level() == 0);

  chip.write(0x31); // the second note of its scale
  CHECK(chip.sounding());
  const int waves = waves_in_a_second(chip);
  CHECK(waves >= 658);
  CHECK(waves <= 660);

  chip.write(0x24); // a modem's
  const int modem = waves_in_a_second(chip);
  CHECK(modem >= 1295);
  CHECK(modem <= 1297);

  chip.write(0x00);
  CHECK_FALSE(chip.sounding());
}

TEST_CASE("PCD3311: a telephone's key is two tones at once", "[pcd3311]") {
  Pcd3311 chip(kClock);
  chip.write(0x15); // 5
  int highest = 0;
  for (int clock = 0; clock < kClock; ++clock) {
    chip.tick();
    highest = std::max(highest, chip.level());
  }
  CHECK(highest > Pcd3311::kPeak);
  CHECK(highest <= 2 * Pcd3311::kPeak);
}
