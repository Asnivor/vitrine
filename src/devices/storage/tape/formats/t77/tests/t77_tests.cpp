// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/t77/t77.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <string>
#include <vector>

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

TEST_CASE("T77: zero and maximum sample counts stay bounded", "[fm7][t77][damage]") {
  using namespace vitrine::devices;
  const std::string signature = "XM7 TAPE IMAGE 0";

  for (const std::uint16_t word :
       {std::uint16_t{0}, std::uint16_t{0x7FFF}, std::uint16_t{0x8000}, std::uint16_t{0xFFFF}}) {
    std::vector<std::uint8_t> tape(signature.begin(), signature.end());
    tape.push_back(static_cast<std::uint8_t>(word >> 8));
    tape.push_back(static_cast<std::uint8_t>(word));
    tape.push_back(static_cast<std::uint8_t>(word >> 8));
    tape.push_back(static_cast<std::uint8_t>(word));
    try {
      const auto blocks = read_t77(tape);
      REQUIRE(blocks.size() == 1);
      CHECK(blocks[0].periods.size() <= 2);
      if (word == 0) {
        CHECK(blocks[0].periods.empty());
      }
    } catch (const TapeFormatError&) {
    } catch (const std::exception& error) {
      FAIL("T77 sample-count case threw std::exception: " << error.what());
    } catch (...) {
      FAIL("T77 sample-count case threw an unexpected exception");
    }
  }
}

TEST_CASE("T77: odd lengths and hostile uniforms are invalid", "[fm7][t77][damage]") {
  using namespace vitrine::devices;
  const std::string signature = "XM7 TAPE IMAGE 0";
  std::vector<std::uint8_t> odd(signature.begin(), signature.end());
  odd.push_back(0);
  CHECK_THROWS_AS(read_t77(odd), TapeFormatError);
  CHECK_THROWS_AS(read_t77(std::vector<std::uint8_t>{}), TapeFormatError);
  CHECK_THROWS_AS(read_t77(std::vector<std::uint8_t>(300, 0)), TapeFormatError);
  CHECK_THROWS_AS(read_t77(std::vector<std::uint8_t>(300, 0xFF)), TapeFormatError);
}

TEST_CASE("T77: zero samples do not create a signal", "[fm7][t77][damage]") {
  using namespace vitrine::devices;
  const std::string signature = "XM7 TAPE IMAGE 0";
  std::vector<std::uint8_t> tape(signature.begin(), signature.end());
  tape.insert(tape.end(), {0, 0, 0, 0, 0, 0, 0, 0});
  CHECK_THROWS_AS(read_t77(tape), TapeFormatError);
}
