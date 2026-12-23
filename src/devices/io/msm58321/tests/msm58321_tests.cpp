// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/msm58321/msm58321.h"

#include <catch2/catch_test_macros.hpp>
#include <string>
#include <vector>

using vitrine::devices::Msm58321;

namespace {

int digit(Msm58321& clock, int reg) {
  clock.write_address(static_cast<std::uint8_t>(reg));
  return clock.read();
}

void set(Msm58321& clock, int reg, int value) {
  clock.write_address(static_cast<std::uint8_t>(reg));
  clock.write(static_cast<std::uint8_t>(value));
}

// Tens of years down to seconds, with the flags taken off.
std::string digits(Msm58321& clock) {
  std::string text;
  for (int reg = 12; reg >= 0; --reg) {
    const int mask = reg == 5 || reg == 8 ? 3 : 15;
    text += static_cast<char>('0' + (digit(clock, reg) & mask));
  }
  return text;
}

} // namespace

TEST_CASE("MSM58321 counts from the date it is given", "[fmtowns][msm58321]") {
  Msm58321 clock;
  CHECK_FALSE(clock.start("1989-13-01 00:00:00"));
  CHECK_FALSE(clock.start("yesterday"));
  REQUIRE(clock.start("1992-02-28 23:59:59"));
  CHECK(digits(clock) == "9202285235959"); // a Friday: 5
  clock.run_to(32767);
  CHECK(digits(clock) == "9202285235959");
  CHECK(clock.busy());
  clock.run_to(32768);
  CHECK(digits(clock) == "9202296000000");
  CHECK(clock.busy());
  clock.run_to(32768 + 14);
  CHECK_FALSE(clock.busy());
}

TEST_CASE("MSM58321 counts twelve hours, and clears its divider", "[fmtowns][msm58321]") {
  Msm58321 clock;
  REQUIRE(clock.start("1999-12-31 00:00:00"));
  set(clock, 5, 0x05); // ten o'clock in the evening
  set(clock, 4, 1);    // eleven
  set(clock, 3, 5);
  set(clock, 2, 9);
  set(clock, 1, 5);
  set(clock, 0, 9);
  clock.run_to(30000);
  set(clock, 13, 0);
  clock.run_to(60000);
  CHECK(digit(clock, 0) == 9);
  clock.run_to(30000 + 32768);
  CHECK(digit(clock, 0) == 0);
  CHECK(digit(clock, 4) == 2); // midnight is 12, in the morning
  CHECK(digit(clock, 5) == 1);
  CHECK(digit(clock, 11) == 0);
  CHECK(digit(clock, 12) == 0);
  CHECK(digit(clock, 7) == 1);

  std::vector<std::byte> bytes;
  auto writer = vitrine::emu::StateArchive::writer(bytes);
  clock.sync_state(writer);
  Msm58321 copy;
  auto reader = vitrine::emu::StateArchive::reader(bytes);
  copy.sync_state(reader);
  clock.run_to(1'000'000);
  copy.run_to(1'000'000);
  CHECK(digits(copy) == digits(clock));
}
