// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/rp5c15/rp5c15.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

namespace {
using vitrine::devices::Rp5c15;

std::vector<std::uint8_t> save(Rp5c15& clock) {
  std::vector<std::byte> bytes;
  auto writer = vitrine::emu::StateArchive::writer(bytes);
  clock.sync_state(writer);
  std::vector<std::uint8_t> out(bytes.size());
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    out[i] = std::to_integer<std::uint8_t>(bytes[i]);
  }
  return out;
}

void load(Rp5c15& clock, const std::vector<std::uint8_t>& image) {
  std::vector<std::byte> bytes(image.size());
  for (std::size_t i = 0; i < image.size(); ++i) {
    bytes[i] = static_cast<std::byte>(image[i]);
  }
  auto reader = vitrine::emu::StateArchive::reader(bytes);
  clock.sync_state(reader);
}
} // namespace

TEST_CASE("RP5C15 keeps BCD time and carries across a leap day", "[rp5c15]") {
  Rp5c15 clock;
  REQUIRE(clock.start("1984-02-28 23:59:59"));
  // Units then tens: 1s is 9, 10s is 0 for 59 seconds, hours 23, day 28, month 2, year 84.
  CHECK(clock.read(0) == 9);
  CHECK(clock.read(1) == 5);
  CHECK(clock.read(4) == 3);
  CHECK(clock.read(5) == 2);
  CHECK(clock.read(7) == 8);
  CHECK(clock.read(8) == 2);
  CHECK(clock.read(11) == 4);
  CHECK(clock.read(12) == 8);
  clock.write(13, 0x08); // mode 0, timer enable
  // One second at a 1 MHz clock.
  clock.advance(1'000'000, 1'000'000);
  CHECK(clock.read(0) == 0);
  CHECK(clock.read(1) == 0);
  CHECK(clock.read(2) == 0);
  CHECK(clock.read(3) == 0);
  CHECK(clock.read(4) == 0);
  CHECK(clock.read(5) == 0);
  CHECK(clock.read(7) == 9); // 29 February 1984
  CHECK(clock.read(11) == 4);
  clock.write(13, 0x01);
  CHECK(clock.read(11) == 0); // bank 1 register 11: the leap-year counter (84 % 4 = 0)
  clock.write(13, 0x00);
}

TEST_CASE("RP5C15 banks and state round trip", "[rp5c15]") {
  Rp5c15 clock;
  REQUIRE(clock.start("1985-01-01 00:00:00"));
  // Tuesday 1 January 1985, 0 = Sunday.
  CHECK(clock.read(6) == 2);
  clock.write(13, 0x01); // bank 1: the alarm registers
  clock.write(4, 0x07);
  clock.write(5, 0x01);
  clock.write(13, 0x00);
  CHECK(clock.read(4) == 0);
  CHECK(clock.read(5) == 0);
  const auto state = save(clock);
  clock.write(13, 0x08);
  clock.advance(2'000'000, 1'000'000);
  CHECK(clock.read(0) == 2);
  load(clock, state);
  CHECK(clock.read(0) == 0);
  CHECK(clock.read(13) == 0);
  clock.write(13, 0x01);
  CHECK(clock.read(4) == 7);
  CHECK(clock.read(5) == 1);
}

TEST_CASE("RP5C15 reset and invalid start leave only valid data", "[rp5c15]") {
  Rp5c15 clock;
  clock.reset();
  CHECK_FALSE(clock.start("1985-02-29 12:00:00"));
  CHECK(clock.read(0) == 0);
  CHECK(clock.read(6) == 0);
  CHECK(clock.read(13) == 0);
  CHECK(clock.alarm_line());

  REQUIRE(clock.start("1984-02-29 12:34:56"));
  CHECK(clock.start("1984-02-30 12:34:56") == false);
  CHECK(clock.read(7) == 9); // the previous valid date remains after the rejected date
  CHECK(clock.read(8) == 2);
  CHECK(clock.read(11) == 4);
  CHECK(clock.read(12) == 8);
}

TEST_CASE("RP5C15 clock and alarm banks keep independent BCD digits", "[rp5c15]") {
  Rp5c15 clock;
  REQUIRE(clock.start("1985-01-01 12:34:56"));

  CHECK(clock.read(2) == 4);
  CHECK(clock.read(3) == 3);
  CHECK(clock.read(4) == 2);
  CHECK(clock.read(5) == 1);
  clock.write(13, 0x01);
  clock.write(2, 0x07);
  clock.write(3, 0x05);
  clock.write(4, 0x03);
  clock.write(5, 0x02);
  CHECK(clock.read(2) == 7);
  CHECK(clock.read(3) == 5);
  CHECK(clock.read(4) == 3);
  CHECK(clock.read(5) == 2);

  clock.write(13, 0x00);
  CHECK(clock.read(2) == 4);
  CHECK(clock.read(3) == 3);
  CHECK(clock.read(4) == 2);
  CHECK(clock.read(5) == 1);
}

TEST_CASE("RP5C15 reset alarm clear zeros the selected alarm digits", "[rp5c15]") {
  Rp5c15 clock;
  REQUIRE(clock.start("1985-01-01 12:34:56"));
  clock.write(13, 0x01);
  clock.write(2, 0x04);
  clock.write(3, 0x03);
  clock.write(4, 0x02);
  clock.write(5, 0x01);
  clock.write(6, 0x02);
  clock.write(7, 0x01);
  clock.write(8, 0x00);

  clock.write(15, 0x01);
  CHECK(clock.read(2) == 0);
  CHECK(clock.read(3) == 0);
  CHECK(clock.read(4) == 0);
  CHECK(clock.read(5) == 0);
  CHECK(clock.read(6) == 0);
  CHECK(clock.read(7) == 0);
  CHECK(clock.read(8) == 0);
}
