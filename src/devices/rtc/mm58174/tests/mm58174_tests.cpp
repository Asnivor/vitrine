// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/rtc/mm58174/mm58174.h"

#include <catch2/catch_test_macros.hpp>

namespace vitrine::devices {
namespace {

constexpr std::int64_t kTick = 100; // the units are milliseconds here
constexpr std::int64_t kSecond = 10 * kTick;

int two_digits(const Mm58174& clock, int units) { return clock.read(units + 1) * 10 + clock.read(units); }

} // namespace

TEST_CASE("MM58174: the time goes on into a leap day", "[mm58174]") {
  Mm58174 clock(kTick);
  clock.set_time(1984, 2, 28, 7, 23, 59);
  clock.run_to(59 * kSecond + 9 * kTick);
  CHECK(two_digits(clock, 2) == 59);
  CHECK(clock.read(1) == 9);
  CHECK(two_digits(clock, 6) == 23);
  clock.run_to(60 * kSecond);
  CHECK(two_digits(clock, 2) == 0);
  CHECK(two_digits(clock, 4) == 0);
  CHECK(two_digits(clock, 6) == 0);
  CHECK(two_digits(clock, 8) == 29);
  CHECK(clock.read(10) == 1);
  clock.run_to(60 * kSecond + 86'400 * kSecond);
  CHECK(two_digits(clock, 8) == 1);
  CHECK(two_digits(clock, 11) == 3);
}

TEST_CASE("MM58174: stopping it clears the seconds, and the digits can be set", "[mm58174]") {
  Mm58174 clock(kTick);
  clock.set_time(1987, 1, 1, 5, 0, 0);
  clock.run_to(12 * kSecond);
  CHECK(two_digits(clock, 2) == 12);
  clock.write(14, 0);
  CHECK(two_digits(clock, 2) == 0);
  clock.write(4, 9);
  clock.write(5, 5);
  clock.write(6, 1);
  clock.write(7, 2);
  clock.write(8, 8);
  clock.write(9, 2);
  clock.write(11, 2);
  clock.write(12, 0);
  clock.write(13, 4); // the year before a leap year
  clock.run_to(100 * kSecond);
  CHECK(two_digits(clock, 2) == 0);
  CHECK(two_digits(clock, 4) == 59);
  CHECK(two_digits(clock, 6) == 21);
  clock.write(14, 1);
  clock.run_to((100 + 3 * 3600) * kSecond);
  CHECK(two_digits(clock, 8) == 1);
  CHECK(two_digits(clock, 11) == 3);
}

} // namespace vitrine::devices
