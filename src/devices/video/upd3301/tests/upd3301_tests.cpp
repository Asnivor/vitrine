// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/upd3301/upd3301.h"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("NEC row DMA carries colour across decoration changes", "[pc88][upd3301]") {
  vitrine::devices::Upd3301 crt;
  crt.write(true, 0);
  for (int value : {0, 24, 7, 0, 0x41}) {
    crt.write(false, static_cast<std::uint8_t>(value));
  }
  crt.write(true, 0x20);
  crt.request(0);
  for (int value : {1, 1, 0, 0x58, 1, 4}) {
    REQUIRE(crt.requesting());
    crt.accept(static_cast<std::uint8_t>(value));
  }
  CHECK_FALSE(crt.requesting());
  crt.latch(0);
  std::array<std::uint8_t, 2048> font{};
  CHECK(crt.colour(1) == 2);
  CHECK(crt.pattern(0, 0, font, false) == 0xF0);
  CHECK(crt.pattern(1, 0, font, false) == 15);
  crt.request(1);
  crt.latch(1);
  CHECK((crt.status() & 8) != 0);
  CHECK((crt.status() & 8) == 0);
}
