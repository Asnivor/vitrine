// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The TEA1002's palette: the Aquarius's 16 colour numbers as MAME's encoder gives them.

#include "devices/video/tea1002/tea1002.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::devices::tea1002_palette;

TEST_CASE("TEA1002: the 16 colours are the encoder's", "[tea1002]") {
  const auto& p = tea1002_palette();
  REQUIRE(p.size() == 16);
  CHECK(p[0] == 0xFF000000u); // black
  CHECK(p[7] == 0xFFFFFFFFu); // white
  CHECK(p[1] == 0xFFC3001Bu); // red
  CHECK(p[2] == 0xFF07BF00u); // green
  CHECK(p[3] == 0xFFC8B907u); // yellow
  CHECK(p[4] == 0xFF0006B7u); // blue
  CHECK(p[8] == 0xFFBFBFBFu); // light grey
  for (const auto c : p) {
    CHECK((c >> 24) == 0xFF);
  }
}
