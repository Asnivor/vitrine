// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/cassette.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

using namespace vitrine::frontend;
using Catch::Approx;

TEST_CASE("the cassette is the shortest standard length the tape fits on", "[frontend][cassette]") {
  CHECK(cassette_at(0, 0).minutes == 10);
  CHECK(cassette_at(0, 300).minutes == 10);  // five minutes: one side of a C10
  CHECK(cassette_at(0, 301).minutes == 15);
  CHECK(cassette_at(0, 25 * 60).minutes == 60);
  CHECK(cassette_at(0, 4 * 3600).minutes == 90);  // longer than any: the longest
}

TEST_CASE("the cassette starts wound on the left reel with the counter at zero", "[frontend][cassette]") {
  const auto c = cassette_at(0, 600);
  CHECK(c.left_degrees == 0);
  CHECK(c.right_degrees == 0);
  CHECK(c.counter == 0);
  CHECK(c.right_scale == Approx(11.0 / 25.0));
  CHECK(c.left_scale > c.right_scale);
}

TEST_CASE("the tape moves from one reel to the other, keeping its area", "[frontend][cassette]") {
  const auto area = [](const Cassette& c) { return c.left_scale * c.left_scale + c.right_scale * c.right_scale; };
  const auto start = cassette_at(0, 1800);
  const auto middle = cassette_at(900, 1800);
  const auto end = cassette_at(1800, 1800);
  CHECK(area(middle) == Approx(area(start)));
  CHECK(area(end) == Approx(area(start)));
  CHECK(end.left_scale == Approx(start.right_scale));  // the left reel is down to its hub
  CHECK(middle.counter > 0);
  CHECK(end.counter > middle.counter);
  // past the end of the side the reels stop
  CHECK(cassette_at(5000, 1800).counter == end.counter);
}

TEST_CASE("the take-up reel turns faster when nearly empty", "[frontend][cassette]") {
  // a tenth of a second at the start against one at the end of a C90 side (well under a turn)
  const auto step = [](double from) {
    double d = cassette_at(from + 0.1, 2700).right_degrees - cassette_at(from, 2700).right_degrees;
    return d > 180 ? d - 360 : d < -180 ? d + 360 : d;
  };
  CHECK(step(0) < 0);  // anticlockwise
  CHECK(step(0) == Approx(-0.1 * 47.625 / 11 * 180 / 3.14159265358979).epsilon(0.01));
  CHECK(std::abs(step(0)) > std::abs(step(2699.9)) * 2);
}
