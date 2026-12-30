// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/rtc/rtc4513/rtc4513.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

using vitrine::devices::Rtc4513;

namespace {

struct Bench {
  std::array<std::uint8_t, Rtc4513::kKept> kept{};
  Rtc4513 clock{kept};

  Bench() { clock.power_on(); }
  void put(unsigned digit) {
    REQUIRE(clock.read(2, 0) == 0x80);
    clock.write(1, static_cast<std::uint8_t>(digit));
    clock.run(8);
  }
  void begin(unsigned command, unsigned place) {
    clock.write(0, 0);
    clock.write(0, 1);
    put(command);
    put(place);
  }
  // The registers from second to weekday, without the mark that the time has changed.
  std::string time() {
    begin(0x0C, 0);
    std::string digits;
    for (int count = 0; count < 13; ++count) {
      digits.push_back("0123456789ABCDEF"[clock.read(1, 0) & ((count % 2 != 0 && count != 11) || count == 12 ? 7 : 15)]);
      clock.run(8);
    }
    return digits;
  }
  void set(std::string_view digits) {
    begin(0x03, 0);
    for (const char digit : digits) {
      put(static_cast<unsigned>(digit - '0'));
    }
  }
  void second() { clock.run(Rtc4513::kSpeed); }
};

} // namespace

TEST_CASE("RTC-4513: it begins in 1995 and goes on", "[rtc4513]") {
  Bench bench;
  CHECK(bench.time() == "0000001010590");
  bench.second();
  CHECK(bench.time() == "1000001010590");
}

TEST_CASE("RTC-4513: the year's end, and a leap year's February", "[rtc4513]") {
  Bench bench;
  bench.set("9595321321590"); // 23:59:59, 31 December 1995, a Sunday
  bench.second();
  CHECK(bench.time() == "0000001010691");
  bench.set("9595328220693"); // 28 February 1996
  bench.second();
  CHECK(bench.time() == "0000009220694");
}

TEST_CASE("RTC-4513: twelve hours, and a second that waits", "[rtc4513]") {
  Bench bench;
  bench.begin(0x03, 15);
  bench.put(0);
  bench.set("9595111010590"); // 11:59:59 in the morning
  bench.second();
  CHECK(bench.time() == "0000251010590"); // 12, and after noon
  bench.begin(0x03, 13);
  bench.put(3); // held
  bench.second();
  CHECK(bench.time() == "0000251010590");
  bench.begin(0x03, 13);
  bench.put(2);
  CHECK(bench.time() == "1000251010590");
}
