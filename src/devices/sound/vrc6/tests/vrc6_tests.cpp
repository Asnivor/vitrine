// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/vrc6/vrc6.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>

using vitrine::devices::Vrc6;

TEST_CASE("VRC6: a pulse and the sawtooth", "[vrc6]") {
  Vrc6 chip;
  SECTION("a pulse of a quarter") {
    chip.write(0, 0, 0x3A);
    chip.write(0, 1, 9);
    chip.write(0, 2, 0x80);
    int high = 0;
    for (int cycle = 0; cycle < 1600; ++cycle) {
      chip.tick();
      CHECK((chip.level() == 0 || chip.level() == 10));
      high += chip.level() != 0 ? 1 : 0;
    }
    CHECK(high >= 395);
    CHECK(high <= 405);
  }
  SECTION("the saw goes up in seven steps") {
    chip.write(2, 0, 8);
    chip.write(2, 1, 0);
    chip.write(2, 2, 0x80);
    int most = 0;
    int falls = 0;
    int before = 0;
    for (int cycle = 0; cycle < 1400; ++cycle) {
      chip.tick();
      most = std::max(most, chip.level());
      falls += chip.level() < before ? 1 : 0;
      before = chip.level();
    }
    CHECK(most == 6);
    CHECK(falls == 100);
  }
  SECTION("all halted") {
    chip.write(0, 0, 0x7F);
    chip.write(0, 2, 0x80);
    chip.write(0, 3, 1);
    const int before = chip.level();
    for (int cycle = 0; cycle < 100; ++cycle) {
      chip.tick();
    }
    CHECK(chip.level() == before);
  }
}
