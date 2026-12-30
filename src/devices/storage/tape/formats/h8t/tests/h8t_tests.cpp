// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/cuts/cuts_interface.h"
#include "devices/storage/tape/formats/h8t/h8t.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

using namespace vitrine::devices;

namespace {

std::vector<std::uint8_t> tape() {
  std::vector<std::uint8_t> bytes(32, 0x16);
  for (const int value : {0x02, 0x81, 0x01, 0x00, 0x03, 0xAA, 0x00, 0xFF}) {
    bytes.push_back(static_cast<std::uint8_t>(value));
  }
  return bytes;
}

} // namespace

TEST_CASE("H8T: a tape begins with sync characters and a start", "[h8t][tape]") {
  CHECK(is_h8t(tape()));
  CHECK_FALSE(is_h8t({}));
  CHECK_FALSE(is_h8t(std::vector<std::uint8_t>(40, 0x16)));
  CHECK_FALSE(is_h8t(std::vector<std::uint8_t>{0x16, 0x16, 0x02}));
  CHECK_THROWS_AS(read_h8t(std::vector<std::uint8_t>(100, 0)), TapeFormatError);
}

TEST_CASE("H8T: the signal has the image's characters at 300 baud", "[h8t][tape]") {
  const auto image = tape();
  const auto blocks = read_h8t(image);
  REQUIRE(blocks.size() == 1);

  CutsInterface interface;
  interface.reset();
  interface.set_slow(true);
  std::vector<std::uint8_t> heard;
  constexpr double kTapeClocksPerTick = 3'500'000.0 / CutsInterface::kTicksPerSecond;
  double left = 0;
  bool level = blocks.front().initial_level;
  for (const auto period : blocks.front().periods) {
    left += static_cast<double>(period);
    for (; left > 0; left -= kTapeClocksPerTick) {
      interface.tick(level);
      if (interface.data_ready()) {
        heard.push_back(interface.read_data());
      }
    }
    level = !level;
  }
  CHECK(heard == image);
}

TEST_CASE("H8T: every prefix through the file end is bounded", "[h8t][tape][damage]") {
  const auto image = tape();
  for (std::size_t length = 0; length <= image.size(); ++length) {
    const std::vector<std::uint8_t> cut(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(length));
    if (is_h8t(cut)) {
      try {
        const auto blocks = read_h8t(cut);
        CHECK_FALSE(blocks.empty());
      } catch (const TapeFormatError&) {
      } catch (...) {
        FAIL("H8T reading a prefix raised an exception other than TapeFormatError");
      }
    } else {
      CHECK_THROWS_AS(read_h8t(cut), TapeFormatError);
    }
  }
}

TEST_CASE("H8T: too few sync characters are not a tape", "[h8t][tape][damage]") {
  std::vector<std::uint8_t> image(9, 0x16);
  image.push_back(0x02);
  CHECK_FALSE(is_h8t(image));
  CHECK_THROWS_AS(read_h8t(image), TapeFormatError);

  image.insert(image.begin(), 0x16);
  CHECK(is_h8t(image));
  CHECK_NOTHROW(read_h8t(image));
}

TEST_CASE("H8T: an empty image and constant bytes are rejected", "[h8t][tape][damage]") {
  CHECK_FALSE(is_h8t(std::vector<std::uint8_t>{}));
  CHECK_THROWS_AS(read_h8t(std::vector<std::uint8_t>{}), TapeFormatError);

  CHECK_FALSE(is_h8t(std::vector<std::uint8_t>(300, 0x00)));
  CHECK_FALSE(is_h8t(std::vector<std::uint8_t>(300, 0xFF)));
  CHECK_THROWS_AS(read_h8t(std::vector<std::uint8_t>(300, 0x00)), TapeFormatError);
  CHECK_THROWS_AS(read_h8t(std::vector<std::uint8_t>(300, 0xFF)), TapeFormatError);
}

TEST_CASE("H8T: a damaged start character is rejected", "[h8t][tape][damage]") {
  auto image = tape();
  image[32] = 0x03;
  CHECK_FALSE(is_h8t(image));
  CHECK_THROWS_AS(read_h8t(image), TapeFormatError);

  for (std::uint8_t value : {std::uint8_t{0x00}, std::uint8_t{0x16}, std::uint8_t{0xFF}}) {
    image = tape();
    image[32] = value;
    CHECK_FALSE(is_h8t(image));
  }
}

TEST_CASE("H8T: a sync run of the largest ordinary size remains readable", "[h8t][tape][damage]") {
  std::vector<std::uint8_t> image(255, 0x16);
  image.insert(image.end(), {0x02, 0x81, 0x00});
  CHECK(is_h8t(image));
  const auto blocks = read_h8t(image);
  REQUIRE(blocks.size() == 1);
  CHECK(blocks.front().periods.size() == blocks.front().levels.size());
  CHECK_FALSE(blocks.front().periods.empty());
}
