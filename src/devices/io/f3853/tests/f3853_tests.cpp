// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/f3853/f3853.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <set>

using vitrine::devices::F3853;

TEST_CASE("F3853 timer", "[f3853]") {
  F3853 chip;
  chip.reset();
  chip.write(0, 0x12, 0);
  chip.write(1, 0xF4, 0);
  CHECK(chip.read(0) == 0x12);
  CHECK(chip.read(1) == 0xF4);
  CHECK(chip.read(2) == 0);

  std::set<int> counts;
  for (int value = 0; value < 0xFF; ++value) {
    counts.insert(F3853::counts_left(static_cast<std::uint8_t>(value)));
  }
  CHECK(counts.size() == 255); // every state but FFh is on the way

  chip.write(2, 3, 0);
  chip.write(3, 0x20, 1000);
  const std::int64_t due = 1000 + std::int64_t{31} * F3853::counts_left(0x20);
  chip.run_to(due - 1);
  CHECK_FALSE(chip.interrupt());
  chip.run_to(due);
  CHECK(chip.interrupt());
  CHECK(chip.acknowledge() == 0x1274);
  CHECK_FALSE(chip.interrupt());
  chip.run_to(due + 31 * 255 - 1);
  CHECK_FALSE(chip.interrupt());
  chip.run_to(due + 31 * 255);
  CHECK(chip.interrupt());

  chip.write(3, 0xFF, due + 31 * 255); // stops it, and takes the request back
  chip.run_to(due + 1'000'000);
  CHECK_FALSE(chip.interrupt());
}

TEST_CASE("F3853 external interrupt", "[f3853]") {
  F3853 chip;
  chip.reset();
  chip.write(0, 0x12, 0);
  chip.write(1, 0x34, 0);
  chip.set_external(true);
  CHECK_FALSE(chip.interrupt()); // not enabled
  chip.set_external(false);
  chip.write(2, 1, 0);
  chip.set_external(true);
  chip.set_external(true);
  CHECK(chip.interrupt());
  CHECK(chip.acknowledge() == 0x12B4);
  chip.set_external(true);
  CHECK_FALSE(chip.interrupt());
}
