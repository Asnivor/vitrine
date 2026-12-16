// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/upd1990a/upd1990a.h"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("Calendar shifts elapsed BCD time least significant bit first", "[pc88][upd1990a]") {
  vitrine::devices::Upd1990a clock;
  clock.advance(729, 10);
  clock.pins(3, true, false);
  clock.pins(1, false, false);
  clock.pins(1, true, false);
  std::uint64_t value = 0;
  for (int bit = 0; bit < 40; ++bit) {
    value |= static_cast<std::uint64_t>(clock.output()) << bit;
    clock.pins(1, false, true);
    clock.pins(1, false, false);
  }
  CHECK(value == 0x1501000112);
}
