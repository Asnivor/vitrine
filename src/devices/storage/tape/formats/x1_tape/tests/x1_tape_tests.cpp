// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Barry Rodewald
// Derived from: MAME @ db241df3f0 src/lib/formats/x1_tap.cpp (packed samples)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/x1_tape/x1_tape.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace vitrine::devices {

TEST_CASE("X1 legacy TAP packed samples", "[x1_tape]") {
  std::vector<std::uint8_t> file(4 + 1);
  file[0] = 0x80;
  file[1] = 0xbb;
  file[2] = 0x00;
  file[3] = 0x00; // 48,000 Hz
  file[4] = 0xa0;
  const auto blocks = read_x1_tape(file, "TEST.TAP");
  REQUIRE_FALSE(blocks.empty());
  CHECK(blocks.front().type == TapeBlockType::DirectRecording);
  CHECK_FALSE(blocks.front().periods.empty());
}

TEST_CASE("X1 modern TAP heading and bit count", "[x1_tape]") {
  std::vector<std::uint8_t> file(40 + 1);
  file[0] = 'T';
  file[1] = 'A';
  file[2] = 'P';
  file[3] = 'E';
  file[28] = 0x80;
  file[29] = 0xbb;
  file[30] = 0;
  file[31] = 0;
  file[32] = 4;
  file[33] = 0;
  file[34] = 0;
  file[35] = 0;
  file[40] = 0xb1;
  const auto blocks = read_x1_tape(file, "MODERN.TAP");
  REQUIRE_FALSE(blocks.empty());
  CHECK(blocks.front().periods.size() >= 2);
}

TEST_CASE("X1 CAS runs and name variants", "[x1_tape]") {
  std::vector<std::uint8_t> file = {0x86, 0x8c, 0x06, 0x0c, 0x86};
  const auto upper = read_x1_tape(file, "SATELLITE.CAS");
  const auto lower = read_x1_tape(file, "satellite.cas");
  REQUIRE_FALSE(upper.empty());
  REQUIRE_FALSE(lower.empty());
  CHECK(upper[0].type == TapeBlockType::DirectRecording);
  CHECK(upper[0].periods == lower[0].periods);
}

TEST_CASE("X1 tape rejects short and invalid-rate images", "[x1_tape]") {
  CHECK_THROWS_AS(read_x1_tape(std::vector<std::uint8_t>{0, 1, 2, 3}, "X.TAP"), std::runtime_error);

  std::vector<std::uint8_t> bad_rate(5);
  bad_rate[0] = 0xf4;
  bad_rate[1] = 0x01;
  bad_rate[2] = 0;
  bad_rate[3] = 0;
  CHECK_THROWS_AS(read_x1_tape(bad_rate, "BAD.TAP"), std::runtime_error);
}

TEST_CASE("X1 legacy TAP prefixes stop cleanly at every first-byte cut", "[x1_tape][damage]") {
  std::vector<std::uint8_t> file(300);
  file[0] = 0x80;
  file[1] = 0xBB;
  file[2] = 0;
  file[3] = 0;
  for (std::size_t index = 4; index < file.size(); ++index) {
    file[index] = static_cast<std::uint8_t>(index & 0x7F);
  }

  for (std::size_t length = 0; length <= file.size(); ++length) {
    const std::vector<std::uint8_t> prefix(file.begin(), file.begin() + static_cast<std::ptrdiff_t>(length));
    if (length < 5) {
      CHECK_THROWS_AS(read_x1_tape(prefix, "CUT.TAP"), std::runtime_error);
    } else {
      const auto blocks = read_x1_tape(prefix, "CUT.TAP");
      CHECK_FALSE(blocks.empty());
    }
  }
}

TEST_CASE("X1 modern TAP cuts in the heading and bit count are bounded", "[x1_tape][damage]") {
  std::vector<std::uint8_t> file(300);
  file[0] = 'T';
  file[1] = 'A';
  file[2] = 'P';
  file[3] = 'E';
  file[28] = 0x80;
  file[29] = 0xBB;
  file[30] = 0;
  file[31] = 0;
  file[32] = 4;
  file[33] = 0;
  file[34] = 0;
  file[35] = 0;
  for (std::size_t index = 40; index < file.size(); ++index) {
    file[index] = static_cast<std::uint8_t>(0x80 | (index & 0x7F));
  }

  for (std::size_t length = 0; length <= file.size(); ++length) {
    const std::vector<std::uint8_t> prefix(file.begin(), file.begin() + static_cast<std::ptrdiff_t>(length));
    if (length < 40) {
      CHECK_THROWS_AS(read_x1_tape(prefix, "CUT.TAP"), std::runtime_error);
    } else {
      const auto blocks = read_x1_tape(prefix, "CUT.TAP");
      CHECK(blocks.size() <= 2);
    }
  }
}

TEST_CASE("X1 TAP rates at zero, maximum and beyond are guarded", "[x1_tape][damage]") {
  const std::array<std::uint32_t, 6> rates = {0, 999, 1000, 192000, 192001, 0xFFFFFFFF};
  for (const std::uint32_t rate : rates) {
    std::vector<std::uint8_t> file(5);
    for (std::size_t index = 0; index < 4; ++index) {
      file[index] = static_cast<std::uint8_t>(rate >> (8 * index));
    }
    file[4] = 0xA0;

    if (rate >= 1000 && rate <= 192000) {
      const auto blocks = read_x1_tape(file, "RATE.TAP");
      CHECK(blocks.size() <= 2);
    } else {
      CHECK_THROWS_AS(read_x1_tape(file, "RATE.TAP"), std::runtime_error);
    }
  }
}

TEST_CASE("X1 modern TAP count zero and maximum are bounded", "[x1_tape][damage]") {
  std::vector<std::uint8_t> file(41);
  std::copy_n("TAPE", 4, file.begin());
  file[28] = 0x80;
  file[29] = 0xBB;
  file[30] = 0;
  file[31] = 0;
  file[40] = 0xA0;

  file[32] = 0;
  file[33] = 0;
  file[34] = 0;
  file[35] = 0;
  CHECK(read_x1_tape(file, "ZERO.TAP").empty());

  file[32] = 0xFF;
  file[33] = 0xFF;
  file[34] = 0xFF;
  file[35] = 0xFF;
  const auto maximum = read_x1_tape(file, "MAXIMUM.TAP");
  CHECK(maximum.size() <= 2);
}

TEST_CASE("X1 CAS empty, zero and FF runs are usable or rejected", "[x1_tape][damage]") {
  CHECK_THROWS_AS(read_x1_tape(std::vector<std::uint8_t>{}, "EMPTY.CAS"), std::runtime_error);

  const std::vector<std::uint8_t> zero(300, 0);
  const std::vector<std::uint8_t> ff(300, 0xFF);
  const auto zero_blocks = read_x1_tape(zero, "ZERO.CAS");
  const auto ff_blocks = read_x1_tape(ff, "FF.CAS");
  CHECK(zero_blocks.empty());
  REQUIRE(ff_blocks.size() <= 2);

  CHECK_THROWS_AS(read_x1_tape(std::vector<std::uint8_t>{}, "EMPTY.TAP"), std::runtime_error);
  CHECK_THROWS_AS(read_x1_tape(std::vector<std::uint8_t>(300, 0), "ZERO.TAP"), std::runtime_error);
  CHECK_THROWS_AS(read_x1_tape(std::vector<std::uint8_t>(300, 0xFF), "FF.TAP"), std::runtime_error);
}

} // namespace vitrine::devices
