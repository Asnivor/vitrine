// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/rtc/msm5832/msm5832.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>

using vitrine::devices::Msm5832;

namespace {

constexpr std::uint32_t kHz = 1000;

std::string read_all(Msm5832& clock) {
  std::string out;
  for (int reg = 12; reg >= 0; --reg) {
    clock.set_lines(reg, true, true, false);
    out += static_cast<char>('0' + clock.data());
  }
  clock.set_lines(0, false, false, false);
  return out;
}

void set(Msm5832& clock, int reg, int value) {
  clock.set_data(static_cast<std::uint8_t>(value));
  clock.set_lines(reg, true, false, false);
  clock.set_lines(reg, true, false, true);
  clock.set_lines(reg, true, false, false);
}

} // namespace

TEST_CASE("MSM5832: a program reads the time a digit at a time", "[msm5832]") {
  Msm5832 clock(kHz);
  REQUIRE(clock.start("1983-12-23 09:41:58"));
  // year, month, day, the weekday (a Friday), hours with the 24-hour bit, minutes, seconds
  CHECK(read_all(clock) == "8312235" + std::string(1, static_cast<char>('0' + 8)) + "94158");
  clock.advance(3 * kHz);
  CHECK(read_all(clock).substr(8) == "94201");
  CHECK(clock.data() == 0x0F); // nothing without READ
  CHECK_FALSE(clock.start("1983-13-01 00:00:00"));
  CHECK_FALSE(clock.start("yesterday"));
}

TEST_CASE("MSM5832: HOLD keeps a second back, and the digits can be set", "[msm5832]") {
  Msm5832 clock(kHz);
  REQUIRE(clock.start("1984-02-28 23:59:59"));
  clock.set_lines(0, true, false, false);
  clock.advance(kHz);
  CHECK(clock.digit(0) == 9);
  clock.set_lines(0, false, false, false);
  CHECK(clock.digit(0) == 0);
  CHECK(clock.digit(7) == 9);
  CHECK(clock.digit(8) == (0x04 | 2)); // the 29th, of a leap year

  set(clock, 5, 0x04); // 12-hour mode, PM
  set(clock, 4, 3);
  CHECK(clock.digit(5) == 0x04);
  CHECK(clock.digit(4) == 3);
  set(clock, 5, 0x08 | 1);
  CHECK(clock.digit(5) == (0x08 | 1));
}
