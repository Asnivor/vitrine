// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/fit.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace vitrine::frontend;

TEST_CASE("fit_picture uses the largest whole multiple when integer scaling", "[frontend][fit]") {
  // 320x240 in 1280x800: 3x (960x720) fits, 4x (1280x960) does not.
  STATIC_CHECK(fit_picture(320, 240, 1280, 800, true) == Rect{160, 40, 960, 720});
  // Exactly 4x.
  STATIC_CHECK(fit_picture(320, 240, 1280, 960, true) == Rect{0, 0, 1280, 960});
}

TEST_CASE("fit_picture fills the limiting axis without integer scaling", "[frontend][fit]") {
  STATIC_CHECK(fit_picture(320, 240, 1280, 800, false) == Rect{107, 0, 1066, 800});  // height-limited
  STATIC_CHECK(fit_picture(320, 240, 800, 1280, false) == Rect{0, 340, 800, 600});   // width-limited
}

TEST_CASE("fit_picture falls back to filling when the window is smaller than 1x", "[frontend][fit]") {
  STATIC_CHECK(fit_picture(640, 480, 320, 200, true) == Rect{27, 0, 266, 200});
}

TEST_CASE("fit_picture uses the virtual (aspect-correct) size, not the buffer size", "[frontend][fit]") {
  // A CPC mode 2 picture: 640x200 buffer shown as 640x480.
  STATIC_CHECK(fit_picture(640, 480, 1920, 1080, true) == Rect{320, 60, 1280, 960});
}

TEST_CASE("fit_picture rejects empty sizes", "[frontend][fit]") {
  STATIC_CHECK(fit_picture(0, 240, 1280, 800, true) == Rect{});
  STATIC_CHECK(fit_picture(320, 240, 0, 800, true) == Rect{});
}

TEST_CASE("cover_uv crops the overflowing axis symmetrically", "[frontend][fit]") {
  // 4:3 picture in a 16:10 window: the window is wider, so the height is cropped.
  const auto a = cover_uv(320, 240, 1600, 1000);
  CHECK(a.u0 == 0.0f);
  CHECK(a.u1 == 1.0f);
  CHECK(a.v0 == Catch::Approx((1.0 - (4.0 / 3.0) / 1.6) / 2));
  CHECK(a.v0 + a.v1 == Catch::Approx(1.0));
  // A tall window crops the width.
  const auto b = cover_uv(320, 240, 600, 1000);
  CHECK(b.v0 == 0.0f);
  CHECK(b.u0 > 0.0f);
  CHECK(b.u0 + b.u1 == Catch::Approx(1.0));
}
