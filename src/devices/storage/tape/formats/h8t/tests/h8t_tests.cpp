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
