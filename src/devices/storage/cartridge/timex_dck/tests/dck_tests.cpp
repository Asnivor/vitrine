// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/cartridge/timex_dck/dck.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <stdexcept>
#include <vector>

namespace vitrine::devices {

TEST_CASE("[timex_dck] chunks have bank, index and file bytes", "[timex_dck]") {
  std::vector<std::uint8_t> image(9 + 2 * kDckChunk);
  image[0] = 254; // EXROM
  image[1] = 1;   // empty RAM
  image[2] = 2;   // ROM
  image[3] = 3;   // RAM
  image[4] = 0;
  image[5] = 0;
  image[6] = 0;
  image[7] = 0;
  image[8] = 0;
  std::fill(image.begin() + 9, image.begin() + 9 + kDckChunk, 0x12);
  std::fill(image.begin() + 9 + kDckChunk, image.end(), 0x34);

  const std::vector<DckChunk> chunks = read_dck(image);
  REQUIRE(chunks.size() == 3);
  CHECK(chunks[0].bank == 254);
  CHECK(chunks[0].index == 0);
  CHECK(chunks[0].type == DckChunk::Type::EmptyRam);
  CHECK(chunks[0].data.empty());
  CHECK(chunks[1].bank == 254);
  CHECK(chunks[1].index == 1);
  CHECK(chunks[1].type == DckChunk::Type::Rom);
  REQUIRE(chunks[1].data.size() == kDckChunk);
  CHECK(chunks[1].data.front() == 0x12);
  CHECK(chunks[1].data.back() == 0x12);
  CHECK(chunks[2].index == 2);
  CHECK(chunks[2].type == DckChunk::Type::Ram);
  CHECK(chunks[2].data.front() == 0x34);
  CHECK(chunks[2].data.back() == 0x34);
}

TEST_CASE("[timex_dck] more banks and all nothing chunks are accepted", "[timex_dck]") {
  std::vector<std::uint8_t> image(18);
  image[0] = 255;
  image[9] = 254;
  for (std::size_t at = 1; at < 9; ++at) {
    image[at] = 0;
  }
  for (std::size_t at = 10; at < 18; ++at) {
    image[at] = 0;
  }
  const std::vector<DckChunk> chunks = read_dck(image);
  CHECK(chunks.empty());
}

TEST_CASE("[timex_dck] damaged images throw runtime_error", "[timex_dck]") {
  CHECK_THROWS_AS(read_dck({}), std::runtime_error);
  CHECK_THROWS_AS(read_dck(std::vector<std::uint8_t>(8)), std::runtime_error);
  std::vector<std::uint8_t> unknown(9);
  unknown[1] = 4;
  CHECK_THROWS_AS(read_dck(unknown), std::runtime_error);
  std::vector<std::uint8_t> truncated(9);
  truncated[1] = 2;
  CHECK_THROWS_AS(read_dck(truncated), std::runtime_error);
}

TEST_CASE("[timex_dck] Every short header and data cut is refused or bounded", "[timex_dck][damage]") {
  std::vector<std::uint8_t> image(9 + kDckChunk);
  image[0] = 255;
  image[1] = 2;
  for (std::size_t at = 9; at < image.size(); ++at) {
    image[at] = 0xA5;
  }

  for (std::size_t length = 0; length <= 300; ++length) {
    const std::vector<std::uint8_t> cut(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(length));
    INFO("DCK cut length " << length);
    CHECK_THROWS_AS(read_dck(cut), std::runtime_error);
  }

  const std::size_t middle = 9 + kDckChunk / 2;
  const std::vector<std::uint8_t> header_cut(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(8));
  CHECK_THROWS_AS(read_dck(header_cut), std::runtime_error);
  const std::vector<std::uint8_t> data_cut(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(middle));
  CHECK_THROWS_AS(read_dck(data_cut), std::runtime_error);
  CHECK_THROWS_AS(read_dck(std::vector<std::uint8_t>(image.begin(), image.end() - 1)), std::runtime_error);
}

TEST_CASE("[timex_dck] Empty all zero and all FF images have explicit outcomes", "[timex_dck][damage]") {
  CHECK_THROWS_AS(read_dck({}), std::runtime_error);

  const std::vector<std::uint8_t> zeroes(18, 0);
  CHECK(read_dck(zeroes).empty());

  const std::vector<std::uint8_t> ff(18, 0xff);
  CHECK_THROWS_AS(read_dck(ff), std::runtime_error);
}

TEST_CASE("[timex_dck] Bank and chunk number extremes are accepted or refused", "[timex_dck][damage]") {
  std::vector<std::uint8_t> image(9);
  image[0] = 255;
  image[1] = 1;
  for (std::size_t at = 2; at < 9; ++at) {
    image[at] = 0;
  }
  try {
    const std::vector<DckChunk> chunks = read_dck(image);
    REQUIRE(chunks.size() == 1);
    CHECK(chunks.front().bank == 255);
    CHECK(chunks.front().index == 0);
    CHECK(chunks.front().type == DckChunk::Type::EmptyRam);
  } catch (const std::runtime_error&) {
  }

  std::vector<std::uint8_t> unknown(9, 0);
  unknown[0] = 0;
  unknown[8] = 255;
  CHECK_THROWS_AS(read_dck(unknown), std::runtime_error);
}

TEST_CASE("[timex_dck] A header boundary cannot consume another bank's bytes", "[timex_dck][damage]") {
  std::vector<std::uint8_t> image(18);
  image[0] = 0;
  image[1] = 3;
  for (std::size_t at = 2; at < 9; ++at) {
    image[at] = 0;
  }
  image[9] = 255;
  for (std::size_t at = 10; at < 18; ++at) {
    image[at] = 0;
  }
  CHECK_THROWS_AS(read_dck(image), std::runtime_error);
}

TEST_CASE("[timex_dck] A truncated ROM and RAM at a block boundary are refused", "[timex_dck][damage]") {
  std::vector<std::uint8_t> rom(9 + kDckChunk - 1);
  rom[1] = 2;
  CHECK_THROWS_AS(read_dck(rom), std::runtime_error);

  std::vector<std::uint8_t> ram(9 + kDckChunk - 1);
  ram[1] = 3;
  CHECK_THROWS_AS(read_dck(ram), std::runtime_error);

  std::vector<std::uint8_t> split(9 + kDckChunk);
  split[1] = 2;
  split[2] = 3;
  CHECK_THROWS_AS(read_dck(split), std::runtime_error);
}

} // namespace vitrine::devices
