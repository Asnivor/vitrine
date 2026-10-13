// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/viewer_frame.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using vitrine::frontend::ViewerFrame;
using Catch::Approx;

TEST_CASE("The viewer fits a picture to the window, centred", "[frontend][viewer]") {
  ViewerFrame f;
  f.fit(1000, 800, 2000, 1000);  // wide: the width decides
  CHECK(f.width() == Approx(920));
  CHECK(f.height() == Approx(460));
  CHECK(f.left() == Approx(40));
  CHECK(f.top() == Approx(170));
}

TEST_CASE("Zooming keeps the point under the pointer still", "[frontend][viewer]") {
  ViewerFrame f;
  f.fit(1000, 800, 1000, 800);
  const float x = 700;
  const float y = 300;
  const float px = (x - f.left()) / f.scale();
  const float py = (y - f.top()) / f.scale();
  f.zoom_at(2.0f, x, y);
  CHECK((x - f.left()) / f.scale() == Approx(px));
  CHECK((y - f.top()) / f.scale() == Approx(py));
}

TEST_CASE("A zoomed picture pans but leaves no gap at its edges", "[frontend][viewer]") {
  ViewerFrame f;
  f.fit(1000, 800, 1000, 800);
  f.zoom_at(4.0f, 500, 400);
  f.pan(10000, 10000);  // far past its top-left corner
  CHECK(f.left() == Approx(0));
  CHECK(f.top() == Approx(0));
  f.pan(-100000, -100000);
  CHECK(f.left() + f.width() == Approx(1000));
  CHECK(f.top() + f.height() == Approx(800));
}

TEST_CASE("Double-click goes to actual size and back", "[frontend][viewer]") {
  ViewerFrame f;
  f.fit(1000, 800, 3000, 2400);
  CHECK(f.scale() < 1.0f);
  f.toggle_actual_size(500, 400);
  CHECK(f.scale() == Approx(1.0f));
  f.toggle_actual_size(500, 400);
  CHECK(f.scale() == Approx(f.fit_scale()));
}
