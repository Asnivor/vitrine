// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Bytes written as two tones come back, at the machine's speed and at a recorder's that is a little off.

#include "devices/storage/tape/analysis/fsk_reader.h"
#include "devices/storage/tape/formats/fsk_writer.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <limits>
#include <vector>

using namespace vitrine::devices;

TEST_CASE("The bytes of a two-tone recording are read", "[tape][fsk]") {
  std::vector<std::uint8_t> wanted;
  for (int value = 0; value < 256; ++value) {
    wanted.push_back(static_cast<std::uint8_t>(value));
  }
  constexpr std::size_t kAll = std::numeric_limits<std::size_t>::max();
  for (const int percent : {96, 100, 104}) {
    CAPTURE(percent);
    TapeBlock block;
    block.add_period(40'000, false); // silence, then a click
    block.add_period(300, true);
    constexpr int kLongHalf = 1458;
    constexpr int kShortHalf = 729;
    FskWriter writer(block, {kLongHalf * percent / 100, 4}, {kShortHalf * percent / 100, 8}, 2);
    writer.ones(600);
    for (const auto value : wanted) {
      writer.byte(value);
    }
    writer.ones(20);
    CHECK(read_fsk({&block, 1}, {}, kAll) == wanted);
    CHECK(read_fsk({&block, 1}, {}, 10) == std::vector<std::uint8_t>(wanted.begin(), wanted.begin() + 10));
  }
}
