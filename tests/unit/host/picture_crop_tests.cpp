// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/video/picture_crop.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

using namespace vitrine;
using Area = emu::VideoView::Area;

namespace {

// A picture of the Amiga's shape: 768 x 574, two rows a line, shown at 4:3.
struct Picture {
  std::vector<std::uint32_t> pixels = std::vector<std::uint32_t>(768 * 574);
  emu::VideoView view{pixels.data(), 768, 574, 768, 768, 576, 2};

  emu::VideoView& with(Area used) {
    view.used = used;
    return view;
  }
};

} // namespace

TEST_CASE("A crop keeps the picture's shape and holds all that is used", "[host][crop]") {
  Picture p;
  const auto a = host::crop_area(p.view, {64, 36, 640, 512});
  CHECK(a.h == 512);
  CHECK(a.w == 686); // 512 rows at the picture's own shape
  CHECK(a.y == 36);
  CHECK(a.x <= 64);
  CHECK(a.x + a.w >= 704);
  CHECK(host::crop_area(p.view, {0, 0, 768, 574}) == Area{0, 0, 768, 574});
  // at the picture's edge it stays inside; a strip isn't blown up
  const auto low = host::crop_area(p.view, {64, 474, 640, 100});
  CHECK(low.y + low.h <= 574);
  CHECK(host::crop_area(p.view, {300, 200, 40, 40}).w >= 460);
}

TEST_CASE("A cropped view is part of the picture, at its scale", "[host][crop]") {
  Picture p;
  p.pixels[10 * 768 + 20] = 0xFF123456;
  const auto v = host::crop_view(p.view, {20, 10, 384, 286});
  CHECK(v.row(0)[0] == 0xFF123456);
  CHECK(v.width == 384);
  CHECK(v.height == 286);
  CHECK(v.virtual_width == 384);
  CHECK(v.virtual_height == 287);
  CHECK(v.pitch == 768);
}

TEST_CASE("The crop widens at once and moves in when the picture settles", "[host][crop]") {
  Picture p;
  host::PictureCrop crop;
  CHECK(crop.frame(p.view).width == 768); // no area given: all of it
  CHECK_FALSE(crop.current());
  const int normal = crop.frame(p.with({64, 36, 640, 512})).width;
  CHECK(normal == 686);
  CHECK(crop.frame(p.with({0, 0, 768, 574})).width == 768);
  for (int i = 0; i < 50; ++i) {
    CHECK(crop.frame(p.with({64, 36, 640, 512})).width == 768);
  }
  CHECK(crop.frame(p.with({64, 36, 640, 512})).width == normal);
  CHECK(crop.frame(p.with({})).width == 768);
}
