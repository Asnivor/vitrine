// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/t77/t77.h"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("T77 retains levels and cumulative sample timing", "[fm7][t77]") {
  using namespace vitrine::devices;
  const std::string signature = "XM7 TAPE IMAGE 0";
  std::vector<std::uint8_t> tape(signature.begin(), signature.end());
  REQUIRE_THROWS_AS(read_t77(tape), TapeFormatError);
  tape.insert(tape.end(), {0, 0, 128, 1, 128, 1, 0, 1});
  const auto blocks = read_t77(tape);
  REQUIRE(blocks.size() == 1);
  CHECK(blocks.front().periods == std::vector<int>{31, 32, 32});
  CHECK(blocks.front().levels == std::vector<std::uint8_t>{1, 1, 0});
  tape.pop_back();
  CHECK_THROWS_AS(read_t77(tape), TapeFormatError);
}
