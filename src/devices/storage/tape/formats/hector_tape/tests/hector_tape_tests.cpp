// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/hector_tape/hector_tape.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

TEST_CASE("Hector .k7/.cin tapes become pulse blocks", "[hector][hector_tape]") {
  using vitrine::devices::read_hector_tape;
  // One block of two bytes: length 2, then 0x55 and 0xAA.
  const std::uint8_t image[]{2, 0x55, 0xAA};
  const auto k7 = read_hector_tape(image, "game.k7");
  const auto cin = read_hector_tape(image, "game.cin");
  REQUIRE(!k7.empty());
  CHECK(k7.front().periods == cin.front().periods);
  CHECK(k7.front().periods.size() == k7.front().levels.size());
  CHECK(!k7.front().periods.empty());
  int total = 0;
  for (const int period : k7.front().periods) {
    CHECK(period > 0);
    total += period;
  }
  CHECK(total > 100000); // the long synchronising tone alone is 764 cycles of about 1.7 ms
  CHECK(k7.front().data == std::vector<std::uint8_t>({2, 0x55, 0xAA}));
  // A truncated block is an error.
  const std::uint8_t bad[]{5, 0x00};
  CHECK_THROWS_AS(read_hector_tape(bad, "bad.k7"), vitrine::devices::TapeFormatError);
}

TEST_CASE("Hector .for tapes are 822-byte blocks", "[hector][hector_tape]") {
  using vitrine::devices::read_hector_tape;
  const std::vector<std::uint8_t> image(822, 0x3C);
  const auto blocks = read_hector_tape(image, "screen.for");
  REQUIRE(blocks.size() == 2);
  CHECK(blocks.front().data.size() == 822);
  CHECK(!blocks.front().periods.empty());
  const std::uint8_t short_image[10]{};
  CHECK_THROWS_AS(read_hector_tape(short_image, "bad.for"), vitrine::devices::TapeFormatError);
  CHECK_THROWS_AS(read_hector_tape(image, "other.bin"), vitrine::devices::TapeFormatError);
}
