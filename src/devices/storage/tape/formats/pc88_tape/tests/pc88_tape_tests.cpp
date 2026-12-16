// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/pc88_tape/pc88_tape.h"

#include <catch2/catch_test_macros.hpp>

#include <array>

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
