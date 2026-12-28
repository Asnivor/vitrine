// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/rtc/rp5c01/rp5c01.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <vector>

using vitrine::devices::Rp5c01;

// The clock counted at 100 cycles a second: 2000 is a leap year, so the day after 28 February is the 29th. A
// RAM nibble written, saved in a state and overwritten comes back when the state is loaded, and the clock goes
// on from where the state left it.
TEST_CASE("RP5C01 leap day and battery RAM replay", "[rp5c01][msx]") {
  Rp5c01 rtc;
  REQUIRE(rtc.start("2000-02-28 23:59:59"));
  rtc.advance(99, 100);
  rtc.select(7); // the day's units: still the 28th
  CHECK(rtc.read() == 8);
  rtc.select(13);
  rtc.write(11); // block 3 (RAM), the timer on
  rtc.select(12);
  rtc.write(13);
  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  rtc.sync_state(writer);
  rtc.write(1);
  auto reader = vitrine::emu::StateArchive::reader(state);
  rtc.sync_state(reader);
  CHECK(rtc.read() == 13);
  rtc.advance(1, 100); // the second ticks over: midnight on the 29th
  rtc.select(13);
  rtc.write(8); // back to block 0
  rtc.select(7);
  CHECK(rtc.read() == 9);
}

TEST_CASE("RP5C01 starts only a valid fixed date in range", "[rp5c01][msx]") {
  Rp5c01 rtc;
  REQUIRE(rtc.start("1980-01-01 00:00:00"));
  CHECK_FALSE(rtc.start("1979-12-31 23:59:59"));
  CHECK_FALSE(rtc.start("2080-01-01 00:00:00"));
  CHECK_FALSE(rtc.start("2024-02-30 12:00:00"));
  CHECK_FALSE(rtc.start("2024-01-01 24:00:00"));

  // The failed starts leave 1980-01-01 00:00:00 unchanged.
  rtc.select(11);
  CHECK(rtc.read() == 0);
  rtc.select(9);
  CHECK(rtc.read() == 1);
  rtc.select(7);
  CHECK(rtc.read() == 1);
  rtc.select(4);
  CHECK(rtc.read() == 0);
  rtc.select(0);
  CHECK(rtc.read() == 0);
}

TEST_CASE("RP5C01 exposes 24-hour mode and the leap-year counter", "[rp5c01][msx]") {
  Rp5c01 rtc;
  REQUIRE(rtc.start("2000-02-29 23:58:57"));
  rtc.select(13);
  rtc.write(9); // Block 1, timer enabled.
  rtc.select(10);
  CHECK(rtc.read() == 1); // One for 24-hour mode.
  rtc.select(11);
  CHECK(rtc.read() == 0); // 2000 is the leap year itself.
  rtc.select(13);
  rtc.write(8); // Back to block 0.
  rtc.select(6);
  CHECK(rtc.read() == 2); // 2000-02-29 is Tuesday (Sunday is zero).
  rtc.select(12);
  CHECK(rtc.read() == 2); // the years count from 1980: 20
  rtc.select(11);
  CHECK(rtc.read() == 0);
}

TEST_CASE("RP5C01 wraps seconds minutes and hours in a chain", "[rp5c01][msx]") {
  Rp5c01 rtc;
  REQUIRE(rtc.start("2024-05-10 23:59:59"));
  rtc.advance(99, 100);
  rtc.select(0);
  CHECK(rtc.read() == 9); // Seconds units remain 9 with 99 hundredths left.
  rtc.advance(1, 100);

  rtc.select(13);
  rtc.write(8);
  rtc.select(0);
  CHECK(rtc.read() == 0);
  rtc.select(2);
  CHECK(rtc.read() == 0);
  rtc.select(4);
  CHECK(rtc.read() == 0);
  rtc.select(7);
  CHECK(rtc.read() == 1);
  rtc.select(9);
  CHECK(rtc.read() == 5); // still May
  rtc.select(11);
  CHECK(rtc.read() == 4); // the years count from 1980: 44
  rtc.select(12);
  CHECK(rtc.read() == 4);
}

TEST_CASE("RP5C01 does not count February 28 in a non-leap year as February 29", "[rp5c01][msx]") {
  Rp5c01 rtc;
  REQUIRE(rtc.start("2001-02-28 23:59:59"));
  rtc.advance(100, 100);
  rtc.select(13);
  rtc.write(8);
  rtc.select(7);
  CHECK(rtc.read() == 1); // Day is 1 in tens and units split across registers 7 and 8.
  rtc.select(9);
  CHECK(rtc.read() == 3);
  rtc.select(13);
  rtc.write(9);
  rtc.select(11);
  CHECK(rtc.read() == 1); // 2001 is one year after a leap year.
}

TEST_CASE("RP5C01 rolls December into the next year", "[rp5c01][msx]") {
  Rp5c01 rtc;
  REQUIRE(rtc.start("2024-12-31 23:59:59"));
  rtc.advance(100, 100);
  rtc.select(9);
  CHECK(rtc.read() == 1);
  rtc.select(10);
  CHECK(rtc.read() == 0);
  rtc.select(11);
  CHECK(rtc.read() == 5); // 2025 is 45 years from 1980.
  rtc.select(12);
  CHECK(rtc.read() == 4);
  rtc.select(13);
  rtc.write(9);
  rtc.select(11);
  CHECK(rtc.read() == 1); // The next year's leap-year counter advances to one.
}

TEST_CASE("RP5C01 timer enable stops and starts emulated counting", "[rp5c01][msx]") {
  Rp5c01 rtc;
  REQUIRE(rtc.start("2024-01-01 12:34:56"));
  rtc.select(13);
  rtc.write(0); // Block 0, timer disabled.
  rtc.advance(500, 100);
  rtc.select(0);
  CHECK(rtc.read() == 6);

  rtc.select(13);
  rtc.write(8); // Block 0, timer enabled.
  rtc.advance(100, 100);
  rtc.select(0);
  CHECK(rtc.read() == 7);
}

TEST_CASE("RP5C01 divider reset restarts the next whole second", "[rp5c01][msx]") {
  Rp5c01 rtc;
  REQUIRE(rtc.start("2024-01-01 12:34:59"));
  rtc.advance(99, 100);
  rtc.select(15);
  rtc.write(2); // Reset register: its second bit restarts the divider.
  rtc.advance(99, 100);
  rtc.select(0);
  CHECK(rtc.read() == 9); // Still 59 seconds after 99 cycles following the reset.
  rtc.advance(1, 100);
  CHECK(rtc.read() == 0); // The next 100th cycle completes the second.
}

TEST_CASE("RP5C01 separates time blocks and 26 nibbles of battery RAM", "[rp5c01][msx]") {
  Rp5c01 rtc;
  REQUIRE(rtc.start("1980-01-01 00:00:00"));
  rtc.select(13);
  rtc.write(10); // Block 2, timer enabled.
  rtc.select(0);
  rtc.write(13);
  rtc.select(12);
  rtc.write(7);
  rtc.select(0);
  CHECK(rtc.read() == 13);

  rtc.select(13);
  rtc.write(11); // Block 3.
  rtc.select(0);
  rtc.write(6);
  rtc.select(12);
  rtc.write(4);
  CHECK(rtc.read() == 4);
  rtc.select(13);
  rtc.write(10);
  rtc.select(12);
  CHECK(rtc.read() == 7);

  rtc.select(14);
  CHECK(rtc.read() == 0);
  rtc.select(15);
  CHECK(rtc.read() == 0);
  rtc.select(13);
  rtc.write(8);
  rtc.select(0);
  CHECK(rtc.read() == 0); // Block 0's seconds units remain independent of RAM.
}

TEST_CASE("RP5C01 replay matches after a state restore midway through a second", "[rp5c01][msx]") {
  Rp5c01 first;
  Rp5c01 second;
  REQUIRE(first.start("2024-06-30 23:59:59"));
  REQUIRE(second.start("2024-06-30 23:59:59"));
  first.advance(99, 100);
  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  first.sync_state(writer);
  auto reader = vitrine::emu::StateArchive::reader(state);
  second.sync_state(reader);

  first.advance(1, 100);
  second.advance(1, 100);
  for (int register_number : {0, 2, 4, 7, 9, 11}) {
    first.select(static_cast<std::uint8_t>(register_number));
    second.select(static_cast<std::uint8_t>(register_number));
    CHECK(first.read() == second.read());
  }
  first.select(13);
  second.select(13);
  CHECK(first.read() == second.read());
}
