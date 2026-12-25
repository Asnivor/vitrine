// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Canon X-07's tape files become BASIC's own signal.

#include "devices/storage/tape/formats/x07_tape/x07_tape.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <numeric>
#include <vector>

using namespace vitrine;

TEST_CASE("X-07 tape files become the ROM's signal", "[tape][x07]") {
  std::vector<std::uint8_t> file(10, 0xD3);
  file.insert(file.end(), {'T', 'E', 'S', 'T', 0, 0, 0x55, 0x05, 0x00});
  REQUIRE(devices::is_x07_tape(file));
  const auto blocks = devices::read_x07_tape(file);
  REQUIRE(blocks.size() == 2);
  const auto seconds = [](const devices::TapeBlock& block) {
    return static_cast<double>(std::accumulate(block.periods.begin(), block.periods.end(), std::int64_t{0})) / 3.5e6;
  };
  // every bit takes 1/1200 s, and a byte twelve of them
  CHECK(seconds(blocks[0]) == Catch::Approx((2400 + 16 * 12) / 1200.0).epsilon(0.001));
  CHECK(seconds(blocks[1]) == Catch::Approx((300 + 3 * 12 + 600) / 1200.0).epsilon(0.001));
  CHECK(blocks[1].data == std::vector<std::uint8_t>{0x55, 0x05, 0x00});

  file[3] = 0;
  CHECK_FALSE(devices::is_x07_tape(file));
  CHECK_THROWS_AS(devices::read_x07_tape(file), devices::TapeFormatError);
  CHECK_FALSE(devices::is_x07_tape(std::vector<std::uint8_t>(16, 0xD3)));
}
