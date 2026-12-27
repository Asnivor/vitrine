// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The E050-16: read as the ABC 806's CP/M 3 reads it, written back, and its calendar.

#include "devices/io/e0516/e0516.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>

namespace {

using vitrine::devices::E0516;

constexpr std::int64_t kClock = 1000;

void send(E0516& chip, bool bit) {
  chip.set_data(bit);
  chip.set_clock(false);
  chip.set_clock(true);
}

std::array<std::uint8_t, 7> read_all(E0516& chip) {
  chip.set_clock(true);
  chip.set_select(true);
  for (int bit = 0; bit < 4; ++bit) {
    send(chip, true);
  }
  std::array<std::uint8_t, 7> values{};
  for (std::uint8_t& value : values) {
    for (int bit = 0; bit < 8; ++bit) {
      chip.set_clock(false);
      chip.set_clock(true);
      value = static_cast<std::uint8_t>((value >> 1) | (chip.data() ? 0x80 : 0));
    }
  }
  chip.set_select(false);
  return values;
}

void write_register(E0516& chip, int address, std::uint8_t bcd) {
  chip.set_select(true);
  for (int bit = 2; bit >= 0; --bit) {
    send(chip, ((address >> bit) & 1) != 0);
  }
  send(chip, false);
  for (int bit = 0; bit < 8; ++bit) {
    send(chip, ((bcd >> bit) & 1) != 0);
  }
  chip.set_select(false);
}

} // namespace

TEST_CASE("The E050-16 gives its seven registers in turn", "[e0516]") {
  E0516 chip(kClock);
  REQUIRE(chip.start("1984-02-29 13:45:27")); // a Wednesday
  const std::array<std::uint8_t, 7> kExpected = {0x13, 0x45, 0x29, 0x02, 0x84, 0x03, 0x27};
  CHECK(read_all(chip) == kExpected);
  CHECK(chip.data()); // let go of
}

TEST_CASE("The E050-16 with OUTSEL low gives its first bit a clock later", "[e0516]") {
  E0516 chip(kClock, false);
  REQUIRE(chip.start("1984-02-29 13:45:27"));
  const auto registers = read_all(chip); // read as if it were high: each bit is the one before
  CHECK((registers[0] >> 1) == 0x13);
  CHECK(static_cast<std::uint8_t>((registers[1] >> 1) | (registers[2] << 7)) == 0x45);
}

TEST_CASE("The E050-16 takes a register back as it gives it", "[e0516]") {
  E0516 chip(kClock);
  REQUIRE(chip.start("1984-02-29 13:45:27"));
  write_register(chip, 1, 0x38);
  CHECK(read_all(chip)[1] == 0x38);
  CHECK(read_all(chip)[0] == 0x13);
}

TEST_CASE("The E050-16 counts through a leap day and a year's end", "[e0516]") {
  E0516 chip(kClock);
  REQUIRE(chip.start("1984-02-28 23:59:59"));
  chip.run_to(kClock);
  const std::array<std::uint8_t, 7> kLeapDay = {0x00, 0x00, 0x29, 0x02, 0x84, 0x03, 0x00};
  CHECK(read_all(chip) == kLeapDay);
  REQUIRE(chip.start("1999-12-31 23:59:58"));
  chip.run_to(3 * kClock);
  const std::array<std::uint8_t, 7> kNewYear = {0x00, 0x00, 0x01, 0x01, 0x00, 0x06, 0x00};
  CHECK(read_all(chip) == kNewYear);
}

TEST_CASE("The E050-16 refuses what isn't a date", "[e0516]") {
  E0516 chip(kClock);
  CHECK_FALSE(chip.start("1983-02-29 00:00:00"));
  CHECK_FALSE(chip.start("today"));
}
