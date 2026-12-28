// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Canon X-07's tape files become BASIC's own signal.

#include "devices/storage/tape/formats/x07_tape/x07_tape.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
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

TEST_CASE("X-07 tape prefixes stop cleanly at every first-byte cut", "[tape][x07][damage]") {
  std::vector<std::uint8_t> file(300);
  std::fill(file.begin(), file.begin() + 10, 0xD3);
  const std::vector<std::uint8_t> name = {'T', 'E', 'S', 'T', 0, 0};
  std::copy(name.begin(), name.end(), file.begin() + 10);
  std::iota(file.begin() + 16, file.end(), std::uint8_t{0});

  for (std::size_t length = 0; length <= file.size(); ++length) {
    const std::vector<std::uint8_t> prefix(file.begin(), file.begin() + static_cast<std::ptrdiff_t>(length));
    if (length <= 16) {
      CHECK_FALSE(devices::is_x07_tape(prefix));
      CHECK_THROWS_AS(devices::read_x07_tape(prefix), devices::TapeFormatError);
    } else {
      CHECK(devices::is_x07_tape(prefix));
      CHECK_NOTHROW(devices::read_x07_tape(prefix));
    }
  }
}

TEST_CASE("X-07 tape header and program cuts are harmless", "[tape][x07][damage]") {
  std::vector<std::uint8_t> file(300);
  std::fill(file.begin(), file.begin() + 10, 0xD3);
  std::copy_n("TEST\0\0", 6, file.begin() + 10);
  std::iota(file.begin() + 16, file.end(), std::uint8_t{0});

  const std::vector<std::size_t> cuts = {12, 15, 16};
  for (const std::size_t cut : cuts) {
    const std::vector<std::uint8_t> prefix(file.begin(), file.begin() + static_cast<std::ptrdiff_t>(cut));
    CHECK_FALSE(devices::is_x07_tape(prefix));
    CHECK_THROWS_AS(devices::read_x07_tape(prefix), devices::TapeFormatError);
  }

  const std::vector<std::uint8_t> program_cut(file.begin(), file.begin() + 150);
  CHECK(devices::is_x07_tape(program_cut));
  CHECK_NOTHROW(devices::read_x07_tape(program_cut));

  file[12] = 0xFF;
  file[17] = 0;
  CHECK(devices::is_x07_tape(file));
  const auto blocks = devices::read_x07_tape(file);
  REQUIRE(blocks.size() == 2);
  CHECK_FALSE(blocks[0].periods.empty());
  CHECK(blocks[1].data.size() == 284);
}

TEST_CASE("X-07 tape empty, zero and FF images are refused or safely usable", "[tape][x07][damage]") {
  CHECK_FALSE(devices::is_x07_tape({}));
  CHECK_THROWS_AS(devices::read_x07_tape(std::vector<std::uint8_t>{}), devices::TapeFormatError);

  const std::vector<std::uint8_t> zero(300, 0);
  const std::vector<std::uint8_t> ff(300, 0xFF);
  CHECK_FALSE(devices::is_x07_tape(zero));
  CHECK_FALSE(devices::is_x07_tape(ff));
  CHECK_THROWS_AS(devices::read_x07_tape(zero), devices::TapeFormatError);
  CHECK_THROWS_AS(devices::read_x07_tape(ff), devices::TapeFormatError);

  std::vector<std::uint8_t> marks(300, 0xD3);
  CHECK(devices::is_x07_tape(marks));
  const auto blocks = devices::read_x07_tape(marks);
  REQUIRE(blocks.size() == 2);
  CHECK(blocks[1].data.size() == 284);
}

TEST_CASE("X-07 tape non-printable names keep bounded block output", "[tape][x07][damage]") {
  std::vector<std::uint8_t> file(300);
  std::fill(file.begin(), file.begin() + 10, 0xD3);
  std::fill(file.begin() + 10, file.begin() + 16, 0xFF);
  std::iota(file.begin() + 16, file.end(), std::uint8_t{0});

  CHECK(devices::is_x07_tape(file));
  const auto blocks = devices::read_x07_tape(file);
  REQUIRE(blocks.size() == 2);
  CHECK(blocks[1].data.size() == 284);
  CHECK(blocks[0].periods.size() >= 16 * 12);
}
