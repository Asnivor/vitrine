// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/mm58174/mm58174.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using vitrine::devices::Mm58174;

namespace {

constexpr std::int64_t kHz = 1000;

int pair(const Mm58174& clock, int units) { return clock.read(units + 1) * 10 + clock.read(units); }

} // namespace

TEST_CASE("MM58174: a date is set and read back digit by digit", "[mm58174]") {
  Mm58174 clock(kHz);
  CHECK(!clock.start("not a date"));
  REQUIRE(clock.start("1984-02-28 23:59:58"));
  CHECK(pair(clock, Mm58174::kSeconds) == 58);
  CHECK(pair(clock, Mm58174::kMinutes) == 59);
  CHECK(pair(clock, Mm58174::kHours) == 23);
  CHECK(pair(clock, Mm58174::kDays) == 28);
  CHECK(pair(clock, Mm58174::kMonths) == 2);
  CHECK(clock.read(Mm58174::kWeekday) == 3); // a Tuesday, Sunday being 1
  CHECK(clock.read(Mm58174::kLeapYear) == 0x0F);
}

TEST_CASE("MM58174: it counts over midnight into a leap day, and not in another year", "[mm58174]") {
  Mm58174 clock(kHz);
  REQUIRE(clock.start("1984-02-28 23:59:58"));
  clock.run_to(2 * kHz);
  CHECK(pair(clock, Mm58174::kDays) == 29);
  CHECK(pair(clock, Mm58174::kMonths) == 2);
  CHECK(pair(clock, Mm58174::kHours) == 0);
  CHECK(clock.read(Mm58174::kWeekday) == 4);
  CHECK(clock.read(Mm58174::kTenths) == 0);
  clock.run_to(2 * kHz + 300);
  CHECK(clock.read(Mm58174::kTenths) == 3);

  Mm58174 later(kHz);
  REQUIRE(later.start("1985-02-28 23:59:59"));
  later.run_to(kHz);
  CHECK(pair(later, Mm58174::kDays) == 1);
  CHECK(pair(later, Mm58174::kMonths) == 3);
}

TEST_CASE("MM58174: digits are written, and the clock stops and starts", "[mm58174]") {
  Mm58174 clock(kHz);
  REQUIRE(clock.start("1984-01-01 00:00:00"));
  clock.write(Mm58174::kStartStop, 0);
  clock.write(Mm58174::kTenHours, 1);
  clock.write(Mm58174::kHours, 2);
  clock.write(Mm58174::kTenMinutes, 3);
  clock.write(Mm58174::kMinutes, 4);
  clock.run_to(5 * kHz);
  CHECK(pair(clock, Mm58174::kHours) == 12);
  CHECK(pair(clock, Mm58174::kMinutes) == 34);
  CHECK(pair(clock, Mm58174::kSeconds) == 0);
  clock.write(Mm58174::kStartStop, 1);
  clock.run_to(8 * kHz);
  CHECK(pair(clock, Mm58174::kSeconds) == 3);
}
