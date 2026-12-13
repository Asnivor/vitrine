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
