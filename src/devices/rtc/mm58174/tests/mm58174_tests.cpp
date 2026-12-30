// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/rtc/mm58174/mm58174.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <vector>

namespace vitrine::devices {
namespace {

constexpr std::int64_t kTick = 100; // the units are milliseconds here
constexpr std::int64_t kSecond = 10 * kTick;

int two_digits(const Mm58174& clock, int units) { return clock.read(units + 1) * 10 + clock.read(units); }

} // namespace

TEST_CASE("MM58174: the time goes on into a leap day", "[mm58174]") {
  Mm58174 clock(kTick);
  clock.set_time(1984, 2, 28, 7, 23, 59);
  clock.run_to(59 * kSecond + 9 * kTick);
  CHECK(two_digits(clock, 2) == 59);
  CHECK(clock.read(1) == 9);
  CHECK(two_digits(clock, 6) == 23);
  clock.run_to(60 * kSecond);
  CHECK(two_digits(clock, 2) == 0);
  CHECK(two_digits(clock, 4) == 0);
  CHECK(two_digits(clock, 6) == 0);
  CHECK(two_digits(clock, 8) == 29);
  CHECK(clock.read(10) == 1);
  clock.run_to(60 * kSecond + 86'400 * kSecond);
  CHECK(two_digits(clock, 8) == 1);
  CHECK(two_digits(clock, 11) == 3);
}

TEST_CASE("MM58174: stopping it clears the seconds, and the digits can be set", "[mm58174]") {
  Mm58174 clock(kTick);
  clock.set_time(1987, 1, 1, 5, 0, 0);
  clock.run_to(12 * kSecond);
  CHECK(two_digits(clock, 2) == 12);
  clock.write(14, 0);
  CHECK(two_digits(clock, 2) == 0);
  clock.write(4, 9);
  clock.write(5, 5);
  clock.write(6, 1);
  clock.write(7, 2);
  clock.write(8, 8);
  clock.write(9, 2);
  clock.write(11, 2);
  clock.write(12, 0);
  clock.write(13, 4); // the year before a leap year
  clock.run_to(100 * kSecond);
  CHECK(two_digits(clock, 2) == 0);
  CHECK(two_digits(clock, 4) == 59);
  CHECK(two_digits(clock, 6) == 21);
  clock.write(14, 1);
  clock.run_to((100 + 3 * 3600) * kSecond);
  CHECK(two_digits(clock, 8) == 1);
  CHECK(two_digits(clock, 11) == 3);
}

TEST_CASE("MM58174: tenths wrap at ten and one second carries to the seconds", "[mm58174]") {
  Mm58174 clock(kTick);
  clock.set_time(2026, 1, 1, 4, 0, 0);
  clock.run_to(9 * kTick);
  CHECK(clock.read(1) == 9);
  CHECK(two_digits(clock, 2) == 0);

  clock.run_to(kSecond);
  CHECK(clock.read(1) == 0);
  CHECK(two_digits(clock, 2) == 1);

  clock.write(2, 9); // register 2 is seconds and accepts no writes
  CHECK(two_digits(clock, 2) == 1);
  clock.write(3, 9); // register 3 is tens of seconds and accepts no writes
  CHECK(two_digits(clock, 2) == 1);
}

TEST_CASE("MM58174: a minute carry advances the hour, then the day", "[mm58174]") {
  Mm58174 clock(kTick);
  clock.set_time(2026, 1, 1, 4, 23, 59);
  clock.run_to(60 * kSecond);

  CHECK(two_digits(clock, 2) == 0);
  CHECK(two_digits(clock, 4) == 0);
  CHECK(two_digits(clock, 6) == 0);
  CHECK(two_digits(clock, 8) == 2);
  CHECK(clock.read(10) == 5); // Thursday advances to Friday
}

TEST_CASE("MM58174: month and weekday wrap at the end of the range", "[mm58174]") {
  Mm58174 clock(kTick);
  clock.set_time(2026, 12, 31, 7, 23, 59);
  clock.run_to(60 * kSecond);

  CHECK(two_digits(clock, 8) == 1);
  CHECK(two_digits(clock, 11) == 1);
  CHECK(clock.read(10) == 1); // Sunday wraps to the first weekday
}

TEST_CASE("MM58174: stopping preserves minutes and hours but clears tenths and seconds", "[mm58174]") {
  Mm58174 clock(kTick);
  clock.set_time(2026, 4, 8, 3, 12, 34);
  clock.run_to(12 * kSecond + 7 * kTick);
  clock.write(14, 0);

  CHECK(two_digits(clock, 2) == 0);
  CHECK(clock.read(1) == 0);
  CHECK(two_digits(clock, 4) == 34);
  CHECK(two_digits(clock, 6) == 12);

  clock.run_to(100 * kSecond);
  CHECK(two_digits(clock, 4) == 34);
  clock.write(14, 1);
  clock.run_to(160 * kSecond);
  CHECK(two_digits(clock, 2) == 0);
  CHECK(two_digits(clock, 4) == 35);
}

TEST_CASE("MM58174: interrupt register is set and read back with high bits masked", "[mm58174]") {
  Mm58174 clock(kTick);
  clock.write(15, 0xA5);
  CHECK(clock.read(15) == 5);
  clock.write(15, 0xF);
  CHECK(clock.read(15) == 15);
  clock.write(15, 0);
  CHECK(clock.read(15) == 0);
}

TEST_CASE("MM58174: restoring halfway through a second continues identically", "[mm58174]") {
  Mm58174 first(kTick);
  first.set_time(2026, 5, 10, 1, 15, 45);
  first.run_to(5 * kTick);

  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  first.sync_state(writer, "clock");
  Mm58174 restored(kTick);
  auto reader = vitrine::emu::StateArchive::reader(state);
  restored.sync_state(reader, "clock");

  first.run_to(kSecond);
  restored.run_to(kSecond);

  CHECK(first.read(1) == restored.read(1));
  CHECK(two_digits(first, 2) == two_digits(restored, 2));
  CHECK(two_digits(first, 4) == two_digits(restored, 4));
  CHECK(two_digits(first, 6) == two_digits(restored, 6));
  CHECK(first.read(1) == 0);
  CHECK(two_digits(first, 2) == 1);
}

} // namespace vitrine::devices
