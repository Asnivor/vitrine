// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/rational.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using vitrine::Rational;

TEST_CASE("Rational normalises on construction", "[common][rational]") {
  constexpr Rational r{100, 2};
  STATIC_CHECK(r.num == 50);
  STATIC_CHECK(r.den == 1);
  STATIC_CHECK(Rational{6, 4} == Rational{3, 2});
}

TEST_CASE("Rational with a zero denominator collapses to zero", "[common][rational]") {
  constexpr Rational r{5, 0};
  STATIC_CHECK(r == Rational{0, 1});
}

TEST_CASE("CPC refresh rate is exact", "[common][rational]") {
  // 16 MHz master clock, 1024 cycles per line, 312 lines per frame.
  constexpr Rational cpc{16'000'000, 1024 * 312};
  STATIC_CHECK(cpc == Rational{15625, 312});
  CHECK(cpc.to_double() == Catch::Approx(50.080128).epsilon(1e-7));
}

TEST_CASE("scale_floor computes samples per span of frames", "[common][rational]") {
  // 48000 samples/s at 50 Hz -> exactly 960 per frame.
  constexpr Rational samples_per_frame{48000, 50};
  STATIC_CHECK(samples_per_frame.scale_floor(1) == 960);
  STATIC_CHECK(samples_per_frame.scale_floor(3) == 2880);
}
