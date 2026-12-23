// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/upd4990a/upd4990a.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::devices::Upd4990a;

namespace {

void strobe(Upd4990a& clock, int command) {
  clock.pins(command, false, false, false);
  clock.pins(command, false, true, false);
  clock.pins(command, false, false, false);
}

std::uint64_t shift(Upd4990a& clock, int command, std::uint64_t in, int bits) {
  std::uint64_t out = 0;
  for (int i = 0; i < bits; ++i) {
    out |= static_cast<std::uint64_t>(clock.output() ? 1 : 0) << i;
    clock.pins(command, (in >> i & 1) != 0, false, false);
    clock.pins(command, (in >> i & 1) != 0, false, true);
  }
  clock.pins(command, false, false, false);
  return out;
}

} // namespace

TEST_CASE("The uPD4990A counts through a leap day and a new year", "[devices][upd4990a]") {
  Upd4990a clock;
  clock.set("1992-02-28 23:59:59");
  CHECK(clock.calendar() == 0x922528235959); // a Friday
  clock.advance(1, 1);
  CHECK(clock.calendar() == 0x922629000000);
  clock.set("1999-12-31 23:59:58");
  clock.advance(5, 2);
  CHECK(clock.calendar() == 0x001601000000);
}

TEST_CASE("The uPD4990A is read and set by parallel commands", "[devices][upd4990a]") {
  Upd4990a clock;
  clock.set("1990-04-01 12:34:56");
  strobe(clock, 3);
  strobe(clock, 1);
  CHECK(shift(clock, 1, 0x887415081530, 48) == 0x904001123456);
  strobe(clock, 2);
  CHECK(clock.calendar() == 0x887415081530);
  clock.advance(10, 1);
  CHECK(clock.calendar() == 0x887415081530);
  strobe(clock, 0);
  clock.advance(1, 1);
  CHECK(clock.calendar() == 0x887415081531);
}

TEST_CASE("The uPD4990A is read by serial commands", "[devices][upd4990a]") {
  Upd4990a clock;
  clock.set("1990-04-01 12:34:56");
  shift(clock, 7, 3, 4);
  strobe(clock, 7);
  shift(clock, 7, 1, 4);
  strobe(clock, 7);
  CHECK(shift(clock, 7, 0, 48) == 0x904001123456);
}
