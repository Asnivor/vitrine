// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Barry Rodewald
// Derived from: MAME src/lib/formats/x1_tap.cpp (packed samples)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/x1_tape/x1_tape.h"

#include <catch2/catch_test_macros.hpp>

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

} // namespace vitrine::devices
