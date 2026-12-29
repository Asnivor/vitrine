// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/mm5445/mm5445.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using vitrine::devices::Mm5445;

namespace {

bool clock_in(Mm5445& driver, bool bit) {
  driver.set_data(bit);
  driver.set_clock(false);
  return driver.set_clock(true);
}

} // namespace

TEST_CASE("MM5445: a 1 and then 35 bits, of which 33 come out", "[mm5445]") {
  Mm5445 driver;
  constexpr std::uint64_t kWanted = 0x1'8000'0005;
  for (int idle = 0; idle < 10; ++idle)
    CHECK_FALSE(clock_in(driver, false)); // nothing begins without the 1
  for (int message = 0; message < 2; ++message) {
    const std::uint64_t bits = message == 0 ? kWanted : 0x1234;
    CHECK_FALSE(clock_in(driver, true));
    for (int bit = 0; bit < 34; ++bit)
      CHECK_FALSE(clock_in(driver, (bits >> bit & 1) != 0));
    CHECK(clock_in(driver, false));
    CHECK(driver.outputs() == bits);
  }
}

TEST_CASE("MM5445: its enable keeps the data out", "[mm5445]") {
  Mm5445 driver;
  driver.set_enable(true);
  for (int clock = 0; clock < 80; ++clock)
    CHECK_FALSE(clock_in(driver, true));
  CHECK(driver.outputs() == 0);
}
