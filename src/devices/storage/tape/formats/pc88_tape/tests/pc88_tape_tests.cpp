// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/pc88_tape/pc88_tape.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <numeric>
#include <vector>

TEST_CASE("NEC raw tapes have start, eight data and two stop bits", "[pc88][pc88tape]") {
  const std::array<std::uint8_t, 1> data{0};
  for (const bool fast : {false, true}) {
    const auto blocks = vitrine::devices::read_pc88_tape(data, "test.cmt", fast);
    REQUIRE(blocks.size() == 1);
    int duration = 0;
    for (int period : blocks.front().periods) {
      duration += period;
    }
    CHECK(duration == 14'000'000 + 11 * 3'500'000 / (fast ? 1200 : 600));
  }
}

TEST_CASE("NEC monitor files that follow each other get a leader each", "[pc88][pc88tape]") {
  const std::vector<std::uint8_t> file{0x3A, 0x80, 0x00, 0x80, 0x3A, 0x01, 0x05, 0xFA, 0x3A, 0x00, 0x00};
  auto two = file;
  two.insert(two.end(), file.begin(), file.end());
  const auto length = [](const std::vector<std::uint8_t>& image) {
    const auto blocks = vitrine::devices::read_pc88_tape(image, "test.cmt", false);
    const auto& periods = blocks.front().periods;
    return std::accumulate(periods.begin(), periods.end(), std::int64_t{0});
  };
  constexpr std::int64_t kSecond = 3'500'000;
  const auto bytes_of_one = static_cast<std::int64_t>(file.size()) * 11 * kSecond / 600;
  const auto added = length(two) - length(file);
  CHECK(added >= 2 * kSecond + bytes_of_one - 1);
  CHECK(added <= 2 * kSecond + bytes_of_one + 1);
}
