// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/rtc/mm58274/mm58274.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::devices::Mm58274;

namespace {

int two_digits(const Mm58274& clock, int units) { return clock.peek(units + 1) * 10 + clock.peek(units); }

} // namespace

TEST_CASE("MM58274: a leap day and a new year", "[mm58274]") {
  Mm58274 clock(1);
  clock.set_time(1988, 2, 28, 1, 23, 59);
  clock.run_to(600);
  CHECK(two_digits(clock, 8) == 29);
  CHECK(two_digits(clock, 10) == 2);
  CHECK(two_digits(clock, 6) == 0);
  CHECK(clock.peek(14) == 2);
  clock.set_time(1999, 12, 31, 6, 23, 59);
  clock.run_to(1200);
  CHECK(two_digits(clock, 8) == 1);
  CHECK(two_digits(clock, 10) == 1);
  CHECK(two_digits(clock, 12) == 0);
}

TEST_CASE("MM58274: twelve hours", "[mm58274]") {
  Mm58274 clock(1);
  clock.set_time(1988, 1, 1, 6, 0, 59);
  clock.write(15, 0);
  clock.write(7, 1);
  clock.write(6, 1); // 11:59 in the morning
  clock.run_to(600);
  CHECK(two_digits(clock, 6) == 12);
  CHECK((clock.peek(15) & 2) != 0);
  clock.run_to(600 + 36000);
  CHECK(two_digits(clock, 6) == 1);
  CHECK(two_digits(clock, 8) == 1);
  clock.run_to(600 + 12 * 36000);
  CHECK(two_digits(clock, 6) == 12);
  CHECK((clock.peek(15) & 2) == 0);
  CHECK(two_digits(clock, 8) == 2);
}

TEST_CASE("MM58274: its flags, and the clock stopped", "[mm58274]") {
  Mm58274 clock(1);
  clock.set_time(1988, 1, 1, 6, 0, 0);
  clock.run_to(1);
  CHECK(clock.read(0) == 8);
  CHECK(clock.read(0) == 0);
  clock.write(0, 4);
  clock.run_to(500);
  CHECK(two_digits(clock, 2) == 0);
  clock.write(0, 0);
  clock.run_to(520);
  CHECK(two_digits(clock, 2) == 2);
}

TEST_CASE("MM58274: the interrupt, once and again", "[mm58274]") {
  Mm58274 clock(1);
  clock.write(0, 3);
  clock.write(15, 0x0A); // half a second, repeating
  clock.write(0, 2);
  clock.run_to(4);
  CHECK_FALSE(clock.interrupt());
  clock.run_to(5);
  CHECK(clock.interrupt());
  CHECK((clock.read(0) & 1) == 1);
  CHECK_FALSE(clock.interrupt());
  clock.run_to(10);
  CHECK(clock.interrupt());
}
