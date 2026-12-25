// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/ariel/ariel.h"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("Ariel's palette takes three bytes a colour and moves on", "[ariel]") {
  vitrine::devices::Ariel ariel;
  CHECK(ariel.colour(9) == 0xff000000u);
  ariel.write(0, 9);
  for (const int byte : {0x12, 0x34, 0x56, 0x78, 0x9a, 0xbc}) {
    ariel.write(1, static_cast<std::uint8_t>(byte));
  }
  CHECK(ariel.colour(9) == 0xff123456u);
  CHECK(ariel.colour(10) == 0xff789abcu);
  CHECK(ariel.read(0) == 11);
  ariel.write(0, 10);
  CHECK(ariel.read(1) == 0x78);
  CHECK(ariel.peek(1) == 0x9a);
  CHECK(ariel.read(1) == 0x9a);
  ariel.read(0); // back to the first part
  CHECK(ariel.read(1) == 0x78);
}
