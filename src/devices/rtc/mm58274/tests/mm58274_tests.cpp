// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/rtc/mm58274/mm58274.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <vector>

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

TEST_CASE("MM58274: stopping the clock keeps a held time", "[mm58274]") {
  Mm58274 clock(1);
  clock.set_time(1988, 1, 1, 6, 0, 0);
  clock.run_to(10);

  // The changed flag is set by running and is cleared only by reading control 0.
  CHECK(clock.read(0) == 8);
  CHECK(clock.read(0) == 0);

  clock.write(0, 4); // stop clock
  clock.run_to(500);
  CHECK(two_digits(clock, 2) == 1);
  CHECK(clock.peek(1) == 0);

  clock.write(0, 0);
  clock.run_to(520);
  CHECK(two_digits(clock, 2) == 3);
  CHECK(clock.read(0) == 8);
}

TEST_CASE("MM58274: twelve-hour setting crosses noon and midnight", "[mm58274]") {
  Mm58274 clock(1);
  clock.set_time(1988, 1, 1, 6, 11, 59);
  clock.write(15, 0); // leap register: zero leap years, 12-hour, morning
  clock.write(7, 1);
  clock.write(6, 1); // 11:59 AM

  clock.run_to(600);
  CHECK(two_digits(clock, 6) == 12);
  CHECK((clock.peek(15) & 2) != 0); // afternoon

  clock.run_to(600 + 36000);
  CHECK(two_digits(clock, 6) == 1);
  CHECK((clock.peek(15) & 2) != 0); // 1 PM

  clock.run_to(600 + 12 * 36000);
  CHECK(two_digits(clock, 6) == 12);
  CHECK((clock.peek(15) & 2) == 0); // midnight is noon's 12h digit with afternoon clear
  CHECK(two_digits(clock, 8) == 2);
}

TEST_CASE("MM58274: register writes mask to chip digit ranges", "[mm58274]") {
  Mm58274 clock(1);
  clock.set_time(1988, 6, 9, 6, 12, 34);

  clock.write(2, 9);
  clock.write(3, 5 | 8); // tens of seconds: only bits 0 to 2 are stored
  clock.write(4, 9);
  clock.write(5, 5 | 8); // tens of minutes: only bits 0 to 2 are stored
  clock.write(6, 9);
  clock.write(7, 1 | 4); // tens of hours: only bits 0 to 1 are stored
  clock.write(8, 9);
  clock.write(9, 1 | 4); // tens of days: only bits 0 to 1 are stored
  clock.write(10, 2);
  clock.write(11, 1 | 6); // tens of months: only bit 0 is stored
  clock.write(12, 9);
  clock.write(13, 9);
  clock.write(14, 9);

  CHECK(two_digits(clock, 2) == 59);
  CHECK(two_digits(clock, 4) == 59);
  CHECK(two_digits(clock, 6) == 19);
  CHECK(two_digits(clock, 8) == 19);
  CHECK(two_digits(clock, 10) == 12);
  CHECK(two_digits(clock, 12) == 99);
  CHECK(clock.peek(14) == 1);
}

TEST_CASE("MM58274: one-shot interrupt fires once per enable", "[mm58274]") {
  Mm58274 clock(1);
  clock.write(0, 3);     // stop clock interrupt, but select clock settings
  clock.write(15, 0x03); // 1 second, not repeating
  clock.write(0, 2);     // select interrupt register and arm it
  clock.run_to(9);
  CHECK_FALSE(clock.interrupt());
  clock.run_to(10);
  CHECK(clock.interrupt());
  CHECK((clock.read(0) & 1) == 1);
  CHECK_FALSE(clock.interrupt());
  clock.run_to(20);
  CHECK_FALSE(clock.interrupt());
}
