// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Sanyo PHC-25's tape files become BASIC's own signal.

#include "devices/storage/tape/formats/phc_tape/phc_tape.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <numeric>
#include <vector>

using namespace vitrine;

namespace {

std::vector<std::uint8_t> test_file() {
  std::vector<std::uint8_t> file(10, devices::kPhcBasic);
  file.insert(file.end(), {'T', 'E', 'S', 'T', ' ', ' '});
  file.insert(file.end(), {0x0A, 0x00, 0x55, 0xFF});
  return file;
}

double seconds(const devices::TapeBlock& block) {
  return static_cast<double>(std::accumulate(block.periods.begin(), block.periods.end(), std::int64_t{0})) / 3.5e6;
}

} // namespace

TEST_CASE("PHC-25 tape files become the ROM's signal", "[tape][phc25]") {
  const auto file = test_file();
  REQUIRE(devices::is_phc_tape(file));
  const auto blocks = devices::read_phc_tape(file);
  REQUIRE(blocks.size() == 2);
  // every bit takes 1/1200 s, and a byte thirteen of them
  CHECK(seconds(blocks[0]) == Catch::Approx((3000 + 16 * 13) / 1200.0).epsilon(0.0001));
  // three bytes, without the FF that marks the end, and eleven zeros
  CHECK(seconds(blocks[1]) == Catch::Approx((1630 + (3 + 11) * 13) / 1200.0).epsilon(0.0001));
  CHECK(blocks[0].levels.front() == 1);
  CHECK(blocks[1].data == std::vector<std::uint8_t>{0x0A, 0x00, 0x55});

  // the first byte's start bit is one slow wave
  const std::size_t after_leader = std::size_t{3000} * 4;
  CHECK(blocks[0].periods[after_leader] == Catch::Approx(3.5e6 / 2400).margin(1));
  CHECK(blocks[0].periods[0] == Catch::Approx(3.5e6 / 4800).margin(1));
}

TEST_CASE("Files that are no PHC-25 tape are refused", "[tape][phc25]") {
  auto file = test_file();
  file[4] = 0;
  CHECK_FALSE(devices::is_phc_tape(file));
  CHECK_THROWS_AS(devices::read_phc_tape(file), devices::TapeFormatError);
  CHECK_FALSE(devices::is_phc_tape(std::vector<std::uint8_t>(16, devices::kPhcBasic)));
}

TEST_CASE("A PHC-25 file cut inside its data gives a bounded body", "[tape][phc25][damage]") {
  std::vector<std::uint8_t> file(10, devices::kPhcBasic);
  file.insert(file.end(), {'T', 'E', 'S', 'T', ' ', ' '});
  for (std::size_t index = 0; index < 128; ++index) {
    file.push_back(static_cast<std::uint8_t>(index));
  }

  for (std::size_t length = devices::kPhcHeaderSize + 1; length <= file.size(); ++length) {
    const std::vector<std::uint8_t> cut(file.begin(), file.begin() + static_cast<std::ptrdiff_t>(length));
    INFO("data cut " << length);
    REQUIRE(devices::is_phc_tape(cut));
    const auto blocks = devices::read_phc_tape(cut);
    REQUIRE(blocks.size() == 2);
    CHECK(blocks[1].data.size() == length - devices::kPhcHeaderSize);
  }
}

TEST_CASE("PHC-25 uniform and empty files are refused", "[tape][phc25][damage]") {
  CHECK_FALSE(devices::is_phc_tape(std::vector<std::uint8_t>(300, 0xFF)));
  CHECK_THROWS_AS(devices::read_phc_tape(std::vector<std::uint8_t>(300, 0xFF)), devices::TapeFormatError);
  CHECK_FALSE(devices::is_phc_tape(std::vector<std::uint8_t>(300, 0)));
  CHECK_THROWS_AS(devices::read_phc_tape(std::vector<std::uint8_t>(300, 0)), devices::TapeFormatError);
  CHECK_FALSE(devices::is_phc_tape({}));
  CHECK_THROWS_AS(devices::read_phc_tape({}), devices::TapeFormatError);
}
