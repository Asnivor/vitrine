// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/dots/dots.h"

#include <catch2/catch_test_macros.hpp>

using namespace vitrine::devices;

TEST_CASE("Dots: the highest bit is the first dot, and planes go together", "[dots]") {
  const Dots pens = dots_of(0b10000001) | dots_of(0b11000000) << 1 | dots_of(0b00000001) << 2;
  CHECK(dot_at(pens, 0) == 3);
  CHECK(dot_at(pens, 1) == 2);
  CHECK(dot_at(pens, 2) == 0);
  CHECK(dot_at(pens, 7) == 5);
}
