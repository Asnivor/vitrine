// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/pc6001_tape/pc6001_tape.h"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("PC-6001 raw tapes and a single P6T stream", "[pc6001]") {
  const std::uint8_t raw[]{0xD3, 0x55};
  const std::uint8_t wrapped[]{0xD3, 0x55, 'P', '6', 2, 0, 0, 0};
  using vitrine::devices::read_pc6001_tape;
  const auto signal = read_pc6001_tape(raw, "demo.cas", true);
  REQUIRE(signal.size() == 1);
  CHECK(signal.front().periods == read_pc6001_tape(wrapped, "demo.p6t", true).front().periods);
  CHECK(signal.front().periods.size() < read_pc6001_tape(raw, "demo.p6", false).front().periods.size());
  CHECK_THROWS(read_pc6001_tape(raw, "demo.p6t", true));
}
