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
    meter.begins(frame, due * 1'000'000);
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
  std::uint64_t now = 0, frame = 0;
  for (; now < 2000 * kMs; now += 20 * kMs) {
    meter.begins(frame++, now);
  }
  CHECK(meter.rate(now) == 50);
  for (; now < 4000 * kMs; now += 40 * kMs) {
    meter.begins(frame++, now);
  }
  CHECK(meter.rate(now) == 25);
  CHECK(meter.rate(now + 2000 * kMs) == 0);

  meter.begins(10, now + 3000 * kMs); // an earlier state
  meter.begins(40, now + 4000 * kMs);
  CHECK(meter.rate(now + 4000 * kMs) == 30);
}
