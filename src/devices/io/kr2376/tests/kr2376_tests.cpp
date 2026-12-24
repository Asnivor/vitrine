// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/kr2376/kr2376.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>

using vitrine::devices::Kr2376;

TEST_CASE("KR2376: the last key's code, and a strobe that falls between keys", "[kr2376]") {
  constexpr std::int64_t kGap = 100;
  Kr2376 encoder{Kr2376::Variant::Twelve};
  std::array<std::uint32_t, Kr2376::kLines> lines{};
  encoder.scan(lines, false, false, 0, kGap);
  CHECK_FALSE(encoder.strobe(1000));

  lines[5] = 1u << 10; // Q
  encoder.scan(lines, false, false, 1000, kGap);
  CHECK(encoder.code() == 'q');
  CHECK_FALSE(encoder.strobe(1050));
  CHECK(encoder.strobe(1100));

  lines[5] |= 1u << 9; // W too, with the shift
  encoder.scan(lines, true, false, 2000, kGap);
  CHECK(encoder.code() == 'W');
  CHECK_FALSE(encoder.strobe(2000));
  CHECK(encoder.strobe(2100));

  lines[5] = 1u << 10; // W up
  encoder.scan(lines, false, false, 3000, kGap);
  CHECK_FALSE(encoder.strobe(4000));

  lines[7] = 1u << 8;
  encoder.scan(lines, false, true, 5000, kGap);
  CHECK(encoder.code() == 3);
}
