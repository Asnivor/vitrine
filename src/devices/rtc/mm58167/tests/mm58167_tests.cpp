// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/rtc/mm58167/mm58167.h"

#include <catch2/catch_test_macros.hpp>

namespace vitrine::devices {

TEST_CASE("MM58167: it counts, and carries at the end of the year", "[mm58167]") {
  Mm58167 clock;
  clock.set_time(12, 31, 7, 23, 59, 58);
  clock.advance(1'500'000);
  CHECK(clock.read(2) == 0x59);
  CHECK(clock.read(1) == 0x50);
  clock.advance(500'000);
  CHECK(clock.read(2) == 0x00);
  CHECK(clock.read(3) == 0x00);
  CHECK(clock.read(4) == 0x00);
  CHECK(clock.read(5) == 0x01);
  CHECK(clock.read(6) == 0x01);
  CHECK(clock.read(7) == 0x01);
}

TEST_CASE("MM58167: the change bit and the interrupts", "[mm58167]") {
  Mm58167 clock;
  clock.set_time(3, 1, 2, 10, 20, 30);
  (void)clock.read(0x14);
  CHECK(clock.read(0x14) == 0);
  clock.advance(1000);
  CHECK(clock.read(0x14) == 1);
  clock.write(0x11, 0x04); // each second
  CHECK_FALSE(clock.interrupt());
  clock.advance(1'000'000);
  CHECK(clock.interrupt());
  CHECK(clock.read(0x10) == 0x04);
  CHECK_FALSE(clock.interrupt());
}

TEST_CASE("MM58167: setting and resetting", "[mm58167]") {
  Mm58167 clock;
  clock.write(4, 0x17);
  clock.write(3, 0x45);
  clock.write(2, 0x30);
  clock.write(0x15, 0xFF); // go
  CHECK(clock.read(2) == 0x00);
  CHECK(clock.read(3) == 0x45);
  CHECK(clock.read(4) == 0x17);
  clock.write(9, 0x55);
  CHECK(clock.read(9) == 0x55);
  clock.write(0x13, 0xFF);
  CHECK(clock.read(9) == 0x00);
  clock.write(0x12, 0xFF);
  CHECK(clock.read(4) == 0x00);
  CHECK(clock.read(6) == 0x01);
}

TEST_CASE("MM58167: it starts at a date", "[mm58167]") {
  Mm58167 clock;
  REQUIRE(clock.start("1985-06-14 09:05:00"));
  CHECK(clock.read(7) == 0x06);
  CHECK(clock.read(6) == 0x14);
  CHECK(clock.read(5) == 0x06); // a Friday
  CHECK(clock.read(4) == 0x09);
  CHECK_FALSE(clock.start("1985-02-30 09:05:00"));
  CHECK_FALSE(clock.start("today"));
}

} // namespace vitrine::devices
