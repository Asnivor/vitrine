// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/ep128_tape/ep128_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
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

namespace vitrine::devices {

TEST_CASE("EP128 tape: short prefixes are refused or usable", "[tape][ep128_tape][damage]") {
  const auto image = tape(8, {0, 0xFF, 0x80});
  const std::size_t limit = std::min(image.size(), static_cast<std::size_t>(400));
  for (std::size_t length = 0; length <= limit; ++length) {
    const std::span<const std::uint8_t> cut(image.data(), length);
    if (is_ep128_tape(cut)) {
      if (length <= 4096) {
        CHECK_THROWS_AS(read_ep128_tape(cut), TapeFormatError);
      } else {
        try {
          CHECK_FALSE(read_ep128_tape(cut).empty());
        } catch (const TapeFormatError&) {
        }
      }
    } else {
      CHECK_THROWS_AS(read_ep128_tape(cut), TapeFormatError);
    }
  }

  auto cut_data = image;
  cut_data.resize(cut_data.size() - 1);
  CHECK_FALSE(read_ep128_tape(cut_data).empty());
}

TEST_CASE("EP128 tape: empty, FF only and zero only data are refused", "[tape][ep128_tape][damage]") {
  CHECK_FALSE(is_ep128_tape(std::vector<std::uint8_t>{}));
  CHECK_THROWS_AS(read_ep128_tape(std::vector<std::uint8_t>{}), TapeFormatError);

  const std::vector<std::uint8_t> ff(4096 + 8, 0xFF);
  const std::vector<std::uint8_t> zeros(4096 + 8, 0);
  CHECK_FALSE(is_ep128_tape(ff));
  CHECK_FALSE(is_ep128_tape(zeros));
  CHECK_THROWS_AS(read_ep128_tape(ff), TapeFormatError);
  CHECK_THROWS_AS(read_ep128_tape(zeros), TapeFormatError);
}

TEST_CASE("EP128 tape: sample widths at zero and maximum are refused", "[tape][ep128_tape][damage]") {
  for (const std::uint32_t bits : {0u, 3u, 16u, 0xFFFFFFFFu}) {
    auto image = tape(1, {0});
    image[8] = static_cast<std::uint8_t>(bits >> 24);
    image[9] = static_cast<std::uint8_t>(bits >> 16);
    image[10] = static_cast<std::uint8_t>(bits >> 8);
    image[11] = static_cast<std::uint8_t>(bits);
    CHECK(is_ep128_tape(image));
    CHECK_THROWS_AS(read_ep128_tape(image), TapeFormatError);
  }
  for (const int bits : {1, 2, 4, 8}) {
    const auto image = tape(static_cast<std::uint8_t>(bits), {0x00, 0xFF});
    CHECK_FALSE(read_ep128_tape(image).empty());
  }
}

TEST_CASE("EP128 tape: sample rates at their boundaries are enforced", "[tape][ep128_tape][damage]") {
  for (const std::uint32_t rate : {0u, 7999u, 192001u, 0xFFFFFFFFu}) {
    auto image = tape(8, {0});
    image[12] = static_cast<std::uint8_t>(rate >> 24);
    image[13] = static_cast<std::uint8_t>(rate >> 16);
    image[14] = static_cast<std::uint8_t>(rate >> 8);
    image[15] = static_cast<std::uint8_t>(rate);
    CHECK(is_ep128_tape(image));
    CHECK_THROWS_AS(read_ep128_tape(image), TapeFormatError);
  }
  for (const std::uint32_t rate : {8000u, 192000u}) {
    auto image = tape(8, {0});
    image[12] = static_cast<std::uint8_t>(rate >> 24);
    image[13] = static_cast<std::uint8_t>(rate >> 16);
    image[14] = static_cast<std::uint8_t>(rate >> 8);
    image[15] = static_cast<std::uint8_t>(rate);
    CHECK_FALSE(read_ep128_tape(image).empty());
  }
}

TEST_CASE("EP128 tape: cuts at the header and sample boundary are bounded", "[tape][ep128_tape][damage]") {
  const auto image = tape(1, {0x0F, 0xC0});
  for (const std::size_t cut : std::vector<std::size_t>{8, 12, 16, 4095, 4096, 4097, 4098, image.size()}) {
    const std::span<const std::uint8_t> damaged(image.data(), cut);
    if (cut <= 4096) {
      CHECK_THROWS_AS(read_ep128_tape(damaged), TapeFormatError);
    } else {
      CHECK_FALSE(read_ep128_tape(damaged).empty());
    }
  }
}

} // namespace vitrine::devices
