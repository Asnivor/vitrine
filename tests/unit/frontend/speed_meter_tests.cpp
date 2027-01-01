// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/speed_meter.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>

using vitrine::frontend::SpeedMeter;

TEST_CASE("The speed shown for a steady machine is steady", "[frontend][speed-meter]") {
  constexpr double kRate = 59.83;
  SpeedMeter meter;
  double least = 1000, most = 0;
  for (std::uint64_t frame = 0; frame < 3000; ++frame) {
    // looked at every millisecond, so a frame starts up to one late
    const auto due = static_cast<std::uint64_t>(static_cast<double>(frame) * 1000 / kRate) + 1;
    meter.begins(due * 1'000'000);
    meter.ran(1);
    if (frame > 60) {
      least = std::min(least, meter.rate(due * 1'000'000));
      most = std::max(most, meter.rate(due * 1'000'000));
    }
  }
  CHECK(least > kRate - 0.15);
  CHECK(most < kRate + 0.15);
}

TEST_CASE("The speed shown follows a machine that slows down or stands still", "[frontend][speed-meter]") {
  constexpr std::uint64_t kMs = 1'000'000;
  SpeedMeter meter;
  std::uint64_t now = 0;
  for (; now < 2000 * kMs; now += 20 * kMs) {
    meter.begins(now);
    meter.ran(1);
  }
  CHECK(meter.rate(now) == 50);
  for (; now < 4000 * kMs; now += 40 * kMs) {
    meter.begins(now);
    meter.ran(1);
  }
  CHECK(meter.rate(now) == 25);
  CHECK(meter.rate(now + 2000 * kMs) == 0);

  meter.begins(now + 3000 * kMs); // and on again
  meter.ran(30);
  meter.begins(now + 4000 * kMs);
  CHECK(meter.rate(now + 4000 * kMs) == 30);
}

TEST_CASE("The speed shown is right when many frames run in a row", "[frontend][speed-meter]") {
  // unthrottled: as many as there is time for between two pictures of the screen
  constexpr std::uint64_t kMs = 1'000'000;
  SpeedMeter meter;
  std::uint64_t now = 0;
  for (; now < 2000 * kMs; now += 16 * kMs) {
    meter.begins(now);
    meter.ran(8);
  }
  CHECK(meter.rate(now) == 500);
}
