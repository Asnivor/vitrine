// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/ep128_tape/ep128_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <initializer_list>
#include <numeric>
#include <vector>

using namespace vitrine::devices;

namespace {

std::vector<std::uint8_t> tape(std::uint8_t bits, std::initializer_list<std::uint8_t> samples) {
  std::vector<std::uint8_t> d{0x02, 0x75, 0xCD, 0x72, 0x1C, 0x44, 0x51, 0x26, 0, 0, 0, bits, 0, 0, 0x5D, 0xC0};
  d.resize(4096, 0xFF);
  d.insert(d.end(), samples);
  return d;
}

} // namespace

TEST_CASE("An ep128emu tape's samples are pulses", "[tape][ep128_tape]") {
  const auto one = tape(1, {0x0F, 0xC0});
  REQUIRE(is_ep128_tape(one));
  const auto blocks = read_ep128_tape(one);
  REQUIRE(blocks.size() == 1);
  // 4, 6 and 6 samples at 24,000 a second, in T-states of 3.5 MHz; the ends are rounded, not the lengths
  CHECK(blocks[0].periods == std::vector<int>{583, 875, 875});
  CHECK(!blocks[0].initial_level);
  CHECK(std::accumulate(blocks[0].periods.begin(), blocks[0].periods.end(), 0) == 16 * 3'500'000 / 24'000);
  // eight bits a sample: the highest decides
  const auto eight = read_ep128_tape(tape(8, {0xF0, 0x80, 0x7F, 0x10, 0xC0}));
  REQUIRE(eight[0].periods.size() == 3);
  CHECK(eight[0].initial_level);
  CHECK(read_tape(one).front().periods == blocks[0].periods);
}

TEST_CASE("A damaged ep128emu tape is refused", "[tape][ep128_tape]") {
  CHECK_THROWS_AS(read_ep128_tape(tape(3, {0})), TapeFormatError);
  CHECK_THROWS_AS(read_ep128_tape(tape(1, {})), TapeFormatError);
  CHECK(!is_ep128_tape(std::vector<std::uint8_t>(8)));
}
