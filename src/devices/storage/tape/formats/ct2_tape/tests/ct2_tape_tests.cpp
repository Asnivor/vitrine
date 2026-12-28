// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/ct2_tape/ct2_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine::devices;

void add_chunk(std::vector<std::uint8_t>& image, std::string_view kind, const std::vector<std::uint8_t>& bytes = {}) {
  image.insert(image.end(), kind.begin(), kind.end());
  image.push_back(static_cast<std::uint8_t>(bytes.size() & 0xFF));
  image.push_back(static_cast<std::uint8_t>(bytes.size() >> 8));
  image.insert(image.end(), bytes.begin(), bytes.end());
}

// A file of three bytes at 1234.
std::vector<std::uint8_t> small_tape() {
  std::vector<std::uint8_t> image = {'C', 'T', 'K', '2'};
  add_chunk(image, "CA");
  add_chunk(image, "CB");
  add_chunk(image, "DA", {0xD4, 0xC5, 0xD3, 0xD4, 0xA0, 0xA0, 0x01, 0x00, 0x34, 0x12, 0x36, 0x12, 0x00});
  add_chunk(image, "CB");
  add_chunk(image, "DA", {0xD4, 0xC5, 0xD3, 0xD4, 0xA0, 0xA0, 0x01, 0x01, 0x0F, 0x80, 0xFF, 0x00});
  return image;
}

} // namespace

TEST_CASE("TK2000 CT2: its files", "[tape][ct2_tape]") {
  const auto image = small_tape();
  REQUIRE(is_ct2(image));
  const auto files = ct2_files(image);
  REQUIRE(files.size() == 1);
  CHECK(files[0].name == "TEST");
  CHECK(files[0].pieces == 1);
  CHECK(files[0].start == 0x1234);
  CHECK(files[0].end == 0x1236);
  CHECK(files[0].data == std::vector<std::uint8_t>{0x0F, 0x80, 0xFF});
}

TEST_CASE("TK2000 CT2: the signal turns over at every half wave", "[tape][ct2_tape]") {
  const auto blocks = ct2_tape_blocks(small_tape());
  REQUIRE(blocks.size() == 1);
  const auto& block = blocks.front();
  constexpr std::size_t kLeader = 9472;
  constexpr std::size_t kStart = 64 + 2;
  constexpr std::size_t kBytes = 13 + 12;
  REQUIRE(block.periods.size() == kLeader + 2 * kStart + kBytes * 16 + 1);
  for (std::size_t half = 1; half < block.levels.size(); ++half) {
    REQUIRE(block.levels[half] != block.levels[half - 1]);
  }
  // D4's first bits, 1 1 0, after the leader and the start: a one's half waves are twice as long as a zero's
  const std::size_t first = kLeader + kStart;
  CHECK(block.periods[first] == 2 * block.periods[first + 4]);
  CHECK(block.periods[first] == block.periods[first + 3]);
}

TEST_CASE("TK2000 CT2: what isn't one", "[tape][ct2_tape]") {
  CHECK_FALSE(is_ct2({}));
  auto image = small_tape();
  image[4] = 'X';
  CHECK_FALSE(is_ct2(image));
  CHECK_THROWS_AS(ct2_tape_blocks(image), TapeFormatError);
  image = small_tape();
  image.pop_back(); // its last piece is cut short
  CHECK_FALSE(is_ct2(image));
}

namespace vitrine::devices {

TEST_CASE("TK2000 CT2: every short prefix is harmless or refused", "[tape][ct2_tape][damage]") {
  const auto image = small_tape();
  for (std::size_t length = 0; length <= image.size(); ++length) {
    const std::span<const std::uint8_t> cut(image.data(), length);
    const bool recognised = is_ct2(cut);
    ct2_files(cut);
    if (recognised) {
      const auto blocks = ct2_tape_blocks(cut);
      CHECK_FALSE(blocks.empty());
    } else {
      CHECK_THROWS_AS(ct2_tape_blocks(cut), TapeFormatError);
    }
  }
}

TEST_CASE("TK2000 CT2: cuts in chunk and piece headers are refused or usable", "[tape][ct2_tape][damage]") {
  const auto image = small_tape();
  for (const std::size_t cut : {4u, 5u, 6u, 7u, 12u, 13u, 14u, 15u, 18u, 20u, 28u, 29u, 31u, 38u}) {
    if (cut >= image.size()) {
      continue;
    }
    const std::span<const std::uint8_t> damaged(image.data(), cut);
    ct2_files(damaged);
    if (is_ct2(damaged)) {
      CHECK_FALSE(ct2_tape_blocks(damaged).empty());
    } else {
      CHECK_THROWS_AS(ct2_tape_blocks(damaged), TapeFormatError);
    }
  }
}

TEST_CASE("TK2000 CT2: empty, zeroed and FF only images are not accepted", "[tape][ct2_tape][damage]") {
  CHECK_FALSE(is_ct2(std::vector<std::uint8_t>{}));
  CHECK_THROWS_AS(ct2_tape_blocks(std::vector<std::uint8_t>{}), TapeFormatError);

  const auto size = small_tape().size();
  const std::vector<std::uint8_t> zeros(size, 0);
  const std::vector<std::uint8_t> ff(size, 0xFF);
  CHECK_FALSE(is_ct2(zeros));
  CHECK_FALSE(is_ct2(ff));
  CHECK_THROWS_AS(ct2_tape_blocks(zeros), TapeFormatError);
  CHECK_THROWS_AS(ct2_tape_blocks(ff), TapeFormatError);
}

TEST_CASE("TK2000 CT2: extreme piece fields stay bounded", "[tape][ct2_tape][damage]") {
  auto maximum = small_tape();
  constexpr std::size_t kHeadingStart = 16;
  maximum[kHeadingStart + 6] = 0xFF;
  maximum[kHeadingStart + 8] = 0xFF;
  maximum[kHeadingStart + 9] = 0xFF;
  maximum[kHeadingStart + 10] = 0xFF;
  maximum[kHeadingStart + 11] = 0xFF;
  REQUIRE(is_ct2(maximum));
  const auto files = ct2_files(maximum);
  REQUIRE(files.size() == 1);
  CHECK(files[0].pieces == 0xFF);
  CHECK(files[0].start == 0xFFFF);
  CHECK(files[0].end == 0xFFFF);
  CHECK_FALSE(ct2_tape_blocks(maximum).empty());

  auto zero = maximum;
  zero[kHeadingStart + 6] = 0;
  zero[kHeadingStart + 8] = 0;
  zero[kHeadingStart + 9] = 0;
  zero[kHeadingStart + 10] = 0;
  zero[kHeadingStart + 11] = 0;
  const auto zero_files = ct2_files(zero);
  REQUIRE(zero_files.size() == 1);
  CHECK(zero_files[0].pieces == 0);
  CHECK(zero_files[0].start == 0);
  CHECK(zero_files[0].end == 0);
  CHECK_FALSE(ct2_tape_blocks(zero).empty());
}

} // namespace vitrine::devices
