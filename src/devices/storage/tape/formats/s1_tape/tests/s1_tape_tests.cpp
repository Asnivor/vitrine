// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/s1_tape/s1_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine::devices;

std::vector<std::uint8_t> bytes(std::string_view text) { return {text.begin(), text.end()}; }

std::string bits(std::string_view values) {
  std::string text;
  for (const char value : values) {
    text += '0';
    for (int number = 0; number < 8; ++number) {
      text += ((value >> number) & 1) != 0 ? '1' : '0';
    }
    text += "11";
  }
  return text;
}

const std::string kHeader = bits(std::string_view("\xFF\xFF\x01\x3C\x00\x14", 6));

} // namespace

TEST_CASE("S1 tape: bits", "[tape][s1_tape]") {
  const auto image = bytes("1\r\n0" + kHeader);
  REQUIRE(is_s1_bits(image));
  const auto blocks = read_s1_bits(image);
  REQUIRE(blocks.size() == 1);
  // a one of eight half waves, a zero of four
  const auto& periods = blocks[0].periods;
  REQUIRE(periods.size() > 12);
  CHECK(periods[7] == 729);
  CHECK(periods[8] == 1458);
  CHECK(periods[11] == 1458);

  CHECK_FALSE(is_s1_bits(bytes("0101010101")));
  CHECK_FALSE(is_s1_bits(bytes(kHeader + "2")));
  CHECK_FALSE(is_s1_bits({}));
  CHECK_THROWS_AS(read_s1_bits(bytes("01H")), TapeFormatError);
}

TEST_CASE("S1 tape: MOTOR ,1 makes what follows the silence faster", "[tape][s1_tape]") {
  const std::string silence(600, '0');
  for (const bool fast : {false, true}) {
    DYNAMIC_SECTION((fast ? "MOTOR ,1" : "no MOTOR")) {
      const auto blocks = read_s1_bits(bytes(kHeader + bits(fast ? "10 MOTOR ,1:LOADM" : "10 LOADM") + silence + "10"));
      REQUIRE(blocks.size() == 2);
      CHECK(blocks[0].periods.back() == 3'500'000); // a second of it
      CHECK(blocks[1].periods.size() == (fast ? 6U : 12U));
    }
  }
}

TEST_CASE("S1 tape: levels", "[tape][s1_tape]") {
  const auto image = bytes("101100H\nHLL");
  REQUIRE(is_s1_levels(image));
  const auto blocks = read_s1_levels(image);
  REQUIRE(blocks.size() == 1);
  CHECK(blocks[0].periods == std::vector<int>{729, 729, 1458, 1459, 1458, 1458});
  CHECK(blocks[0].levels == std::vector<std::uint8_t>{1, 0, 1, 0, 1, 0});
  CHECK_FALSE(is_s1_levels(bytes("10X")));
  CHECK_FALSE(is_s1_levels(bytes("\r\n")));
  CHECK_THROWS_AS(read_s1_levels(bytes("10X")), TapeFormatError);
}

TEST_CASE("S1 tape bits stay bounded when cut at every leading byte", "[tape][s1_tape][damage]") {
  const std::string image = kHeader + "10";
  for (std::size_t length = 0; length <= image.size(); ++length) {
    const auto cut = bytes(std::string_view(image.data(), length));
    INFO("cut length " << length);
    if (length == 0) {
      CHECK_FALSE(is_s1_bits(cut));
      CHECK_THROWS_AS(read_s1_bits(cut), TapeFormatError);
    } else {
      const auto blocks = read_s1_bits(cut);
      REQUIRE_FALSE(blocks.empty());
      CHECK(blocks.size() <= 2);
    }
  }
}

TEST_CASE("S1 tape bits cut through the header are identified safely", "[tape][s1_tape][damage]") {
  for (std::size_t length = 1; length < kHeader.size(); ++length) {
    const auto cut = bytes(std::string_view(kHeader.data(), length));
    INFO("header cut " << length);
    const auto blocks = read_s1_bits(cut);
    CHECK(blocks.size() <= 2);
  }
  CHECK_FALSE(is_s1_bits(bytes(kHeader + "2")));
  CHECK_THROWS_AS(read_s1_bits(bytes(kHeader + "2")), TapeFormatError);
}

TEST_CASE("S1 tape levels stay bounded when cut at every leading byte", "[tape][s1_tape][damage]") {
  const auto image = bytes("101100H\nHLL");
  for (std::size_t length = 0; length <= image.size(); ++length) {
    const std::vector<std::uint8_t> cut(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(length));
    INFO("cut length " << length);
    if (length == 0) {
      CHECK_FALSE(is_s1_levels(cut));
      CHECK_THROWS_AS(read_s1_levels(cut), TapeFormatError);
    } else {
      const auto blocks = read_s1_levels(cut);
      REQUIRE(blocks.size() == 1);
      CHECK(blocks[0].periods.size() <= length);
    }
  }
}

TEST_CASE("S1 tape uniform and empty input is accepted or rejected only safely", "[tape][s1_tape][damage]") {
  CHECK_FALSE(is_s1_bits(bytes("")));
  CHECK_THROWS_AS(read_s1_bits(bytes("")), TapeFormatError);
  CHECK_FALSE(is_s1_levels(bytes("")));
  CHECK_THROWS_AS(read_s1_levels(bytes("")), TapeFormatError);

  CHECK_FALSE(is_s1_levels(bytes(std::string(300, '\xFF'))));
  CHECK_THROWS_AS(read_s1_levels(bytes(std::string(300, '\xFF'))), TapeFormatError);
  CHECK_FALSE(is_s1_bits(bytes(std::string(300, '2'))));
  CHECK_THROWS_AS(read_s1_bits(bytes(std::string(300, '2'))), TapeFormatError);
}
