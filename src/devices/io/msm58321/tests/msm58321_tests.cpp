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

TEST_CASE("MSM58321 wraps at midnight and over the century", "[fmtowns][msm58321]") {
  Msm58321 clock;
  REQUIRE(clock.start("1999-12-31 23:59:59"));
  CHECK(digit(clock, 6) == 5); // Zeller gives Friday, where 0 is Sunday
  clock.run_to(32768);
  CHECK(digit(clock, 0) == 0);
  CHECK(digit(clock, 2) == 0);
  CHECK(digit(clock, 4) == 0);
  CHECK(digit(clock, 5) == 8); // midnight in 24-hour mode keeps the mode bit
  CHECK(digit(clock, 7) == 1);
  CHECK(digit(clock, 9) == 1);
  CHECK(digit(clock, 11) == 0);
  CHECK(digit(clock, 12) == 0);
  CHECK(digit(clock, 6) == 6); // Friday becomes Saturday
}

TEST_CASE("MSM58321 keeps 12-hour PM and AM registers consistent", "[fmtowns][msm58321]") {
  Msm58321 clock;
  REQUIRE(clock.start("2000-01-01 12:00:00"));
  set(clock, 5, 5); // PM bit 4 plus ten-hour digit 1
  set(clock, 4, 1); // 11 PM
  set(clock, 3, 0);
  set(clock, 2, 0);
  CHECK(digit(clock, 5) == 5);
  CHECK(digit(clock, 4) == 1);
  set(clock, 5, 1); // PM off: twelve AM is ten-hour digit 1 and hour digit 2
  set(clock, 4, 2);
  CHECK(digit(clock, 5) == 1);
  CHECK(digit(clock, 4) == 2);
  set(clock, 5, 8); // 24-hour mode again
  set(clock, 4, 3);
  CHECK(digit(clock, 5) == 8);
  CHECK(digit(clock, 4) == 3);
}

TEST_CASE("MSM58321 continues alike after a mid-second state restore", "[fmtowns][msm58321]") {
  Msm58321 clock;
  REQUIRE(clock.start("2001-06-30 12:34:56"));
  clock.run_to(5 * 32768 + 16384);
  CHECK(digit(clock, 0) == 1); // five whole seconds have passed

  std::vector<std::byte> bytes;
  auto writer = vitrine::emu::StateArchive::writer(bytes);
  clock.sync_state(writer);
  Msm58321 copy;
  auto reader = vitrine::emu::StateArchive::reader(bytes);
  copy.sync_state(reader);

  clock.run_to(20 * 32768);
  copy.run_to(20 * 32768);
  CHECK(digits(copy) == digits(clock));
  CHECK(copy.busy() == clock.busy());
}
