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
  image[10] = 254;
  for (std::size_t at = 1; at < 9; ++at) {
    image[at] = 0;
  }
  for (std::size_t at = 11; at < 18; ++at) {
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

} // namespace vitrine::devices
