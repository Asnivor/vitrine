// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/mz/gdg.h"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("MZ-800 GDG combines plane masks, colour search, frames and palette", "[mz][gdg]") {
  vitrine::cores::mz::Gdg gdg;
  gdg.reset(true);
  REQUIRE(gdg.text());
  gdg.output(0xce, 0);    // 320 dots, frame A
  gdg.output(0xcc, 0x81); // replace in blue
  gdg.write(0, 0x0f);
  gdg.output(0xcc, 0x42); // OR red into the last two pixels of the nibble
  gdg.write(0, 0x0c);
  gdg.output(0xcd, 0x81); // find just blue
  CHECK(gdg.read(0) == 3);
  gdg.output(0xf0, 0x1f);
  CHECK(gdg.pixel(0, 0) == 0xffffffff);
  gdg.output(0xce, 1); // frame B
  CHECK(gdg.pixel(0, 0) == 0xff000000);
  gdg.output(0xcc, 0x94);
  gdg.write(0, 1);
  CHECK(gdg.pixel(0, 0) == 0xffffffff);
  gdg.output(0xce, 2); // all four planes
  gdg.output(0xcd, 0x85);
  CHECK(gdg.read(0) == 1);
  gdg.output(0xce, 4); // 640 dots
  CHECK(gdg.size() == 16384);
  gdg.output(0xcc, 1);
  gdg.write(0x2000, 0x33);
  gdg.output(0xcd, 1);
  CHECK(gdg.read(0x2000) == 0x33);
  gdg.output(0xce, 6); // two 16 KiB planes
  gdg.output(0xcc, 0xc4);
  gdg.write(0x2000, 0x11);
  CHECK(gdg.read(0x2000) == 0x22);
  gdg.output(0x05cf, 15);
  CHECK(gdg.border() == 0xffffffff);
}
