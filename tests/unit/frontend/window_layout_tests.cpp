// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/window_layout.h"

#include <catch2/catch_test_macros.hpp>

using namespace vitrine::frontend;

namespace {

bool overlap(const WindowPlace& a, const FloatingWindow& aw, const WindowPlace& b, const FloatingWindow& bw) {
  return a.x < b.x + bw.width && b.x < a.x + aw.width && a.y < b.y + bw.height && b.y < a.y + aw.height;
}

} // namespace

TEST_CASE("Floating windows stack down the right, then in a new column", "[frontend][windows]") {
  const WindowArea area{0, 50, 1000, 800};
  std::vector<FloatingWindow> w{{"tape", 300, 400, {}, {}}, {"disk", 300, 300, {}, {}}, {"art", 200, 250, {}, {}}};
  const auto p = stack_windows(w, area, 10);
  REQUIRE(p.size() == 3);
  CHECK(p[0].x == 1000 - 10 - 300);
  CHECK(p[0].y == 60);
  CHECK(p[1].y == 60 + 400 + 10);  // below the first
  CHECK(p[1].x == p[0].x);
  // the third doesn't fit under them: a new column to the left
  CHECK(p[2].y == 60);
  CHECK(p[2].x + 200 <= p[0].x);
  for (std::size_t i = 0; i < w.size(); ++i) {
    for (std::size_t j = i + 1; j < w.size(); ++j) {
      CHECK_FALSE(overlap(p[i], w[i], p[j], w[j]));
    }
  }
}

TEST_CASE("A dragged window stays put, and the others keep clear of it", "[frontend][windows]") {
  const WindowArea area{0, 50, 1000, 800};
  std::vector<FloatingWindow> w{{"tape", 300, 400, {}, {}}, {"disk", 300, 200, 1.0f, 0.0f}};
  const auto p = stack_windows(w, area, 10);
  CHECK(p[1].x == 1000 - 300);  // right edge, at the top
  CHECK(p[1].y == 50);
  CHECK_FALSE(overlap(p[0], w[0], p[1], w[1]));
  // and its fraction round-trips
  const auto [fx, fy] = to_fraction(p[1], 300, 200, area);
  CHECK(fx == 1.0f);
  CHECK(fy == 0.0f);
}

TEST_CASE("A dragged window is kept inside a smaller window", "[frontend][windows]") {
  const WindowArea area{0, 0, 400, 300};
  std::vector<FloatingWindow> w{{"art", 200, 200, 1.0f, 1.0f}};
  const auto p = stack_windows(w, area, 10);
  CHECK(p[0].x == 200);
  CHECK(p[0].y == 100);
}
