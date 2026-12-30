// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/dai_tape/dai_tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine::devices;
using Bytes = std::vector<std::uint8_t>;

void add_part(Bytes& out, const Bytes& bytes) {
  const Bytes length = {static_cast<std::uint8_t>(bytes.size() >> 8), static_cast<std::uint8_t>(bytes.size())};
  out.insert(out.end(), length.begin(), length.end());
  out.push_back(dai_tape_check(length));
  out.insert(out.end(), bytes.begin(), bytes.end());
  out.push_back(dai_tape_check(bytes));
}

Bytes memory_file(std::string_view name, const Bytes& bytes) {
  Bytes out = {'1'};
  add_part(out, Bytes(name.begin(), name.end()));
  add_part(out, {0x00, 0x04});
  add_part(out, bytes);
  return out;
}

} // namespace

TEST_CASE("DAI tape: the check is the ROM's", "[dai][tape]") {
  CHECK(dai_tape_check(Bytes{0x00, 0x17}) == 0x77); // from a tape's own headers
  CHECK(dai_tape_check(Bytes{0x00, 0x02}) == 0x5D);
  CHECK(dai_tape_check(Bytes{0x00, 0x08}) == 0x49);
}

TEST_CASE("DAI tape: files are read back", "[dai][tape]") {
  Bytes image = memory_file("ONE", {1, 2, 3});
  const Bytes second = memory_file("TWO", {4, 5});
  image.insert(image.end(), second.begin(), second.end());
  REQUIRE(is_dai_tape(image));
  const auto files = dai_tape_files(image);
  REQUIRE(files.size() == 2);
  CHECK(files[0].name == "ONE");
  CHECK(files[0].address() == 0x0400);
  CHECK(files[0].second == Bytes{1, 2, 3});
  CHECK(files[0].bad_checks == 0);
  CHECK(files[1].name == "TWO");
  CHECK_FALSE(files[1].cut_short);

  image.resize(image.size() - 3);
  CHECK(dai_tape_files(image)[1].cut_short);
  image[1] = 0x55;
  CHECK_FALSE(is_dai_tape(image));
  CHECK_THROWS_AS(read_dai_tape(image), TapeFormatError);
}

TEST_CASE("DAI tape: a bit is a long and a short cycle", "[dai][tape]") {
  const Bytes image = memory_file("A", {0});
  const auto blocks = read_dai_tape(image);
  REQUIRE(blocks.size() == 1);
  const auto& periods = blocks[0].periods;
  constexpr std::size_t kLeadIn = 2024;
  REQUIRE(periods.size() == (kLeadIn + 1 + 8 + image.size() * 8 + 128) * 4);
  // the start bit is a 1 and the start byte 55h, a 0 first
  const auto bit = [&](std::size_t number) { return periods[number * 4] > periods[number * 4 + 2]; };
  CHECK(bit(kLeadIn));
  for (std::size_t number = 0; number < 8; ++number) {
    CHECK(bit(kLeadIn + 1 + number) == (number % 2 == 1));
  }
  CHECK(blocks[0].levels[0] == 1);
  CHECK(blocks[0].levels[1] == 0);
}

namespace vitrine::devices {

TEST_CASE("DAI tape: every short prefix is harmless or refused", "[dai][tape][damage]") {
  const auto image = memory_file("PREFIX", {1, 2, 3, 4});
  for (std::size_t length = 0; length <= image.size(); ++length) {
    const std::span<const std::uint8_t> cut(image.data(), length);
    dai_tape_files(cut);
    if (is_dai_tape(cut)) {
      CHECK_FALSE(read_dai_tape(cut).empty());
    } else {
      CHECK_THROWS_AS(read_dai_tape(cut), TapeFormatError);
    }
  }
}

TEST_CASE("DAI tape: cuts in names and parts are reported", "[dai][tape][damage]") {
  const auto image = memory_file("CUT", {10, 20, 30});
  for (const std::size_t cut : {1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 11u, 12u, 15u, 18u, 19u}) {
    if (cut >= image.size()) {
      continue;
    }
    const std::span<const std::uint8_t> damaged(image.data(), cut);
    const auto files = dai_tape_files(damaged);
    for (const DaiFile& file : files) {
      CHECK(file.cut_short);
    }
    if (!is_dai_tape(damaged)) {
      CHECK_THROWS_AS(read_dai_tape(damaged), TapeFormatError);
    } else {
      try {
        CHECK_FALSE(read_dai_tape(damaged).empty());
      } catch (const TapeFormatError&) {
      }
    }
  }
}

TEST_CASE("DAI tape: empty, zeroed and FF only images are refused", "[dai][tape][damage]") {
  CHECK_FALSE(is_dai_tape(std::vector<std::uint8_t>{}));
  CHECK_THROWS_AS(read_dai_tape(std::vector<std::uint8_t>{}), TapeFormatError);
  const std::vector<std::uint8_t> zeros(400, 0);
  const std::vector<std::uint8_t> ff(400, 0xFF);
  CHECK_FALSE(is_dai_tape(zeros));
  CHECK_FALSE(is_dai_tape(ff));
  CHECK(dai_tape_files(zeros).empty());
  CHECK(dai_tape_files(ff).empty());
  CHECK_THROWS_AS(read_dai_tape(zeros), TapeFormatError);
  CHECK_THROWS_AS(read_dai_tape(ff), TapeFormatError);
}

TEST_CASE("DAI tape: zero and maximum part lengths stay bounded", "[dai][tape][damage]") {
  auto zero_name = memory_file("Z", {1});
  zero_name[1] = 0;
  zero_name[2] = 0;
  zero_name[3] = dai_tape_check(std::vector<std::uint8_t>{0, 0});
  const auto zero_files = dai_tape_files(zero_name);
  REQUIRE(zero_files.size() == 1);
  CHECK(zero_files[0].name.empty());
  CHECK(zero_files[0].cut_short);

  auto maximum_name = memory_file("MAX", {1});
  maximum_name[1] = 0xFF;
  maximum_name[2] = 0xFF;
  maximum_name[3] = dai_tape_check(std::vector<std::uint8_t>{0xFF, 0xFF});
  CHECK_FALSE(is_dai_tape(maximum_name));
  CHECK(dai_tape_files(maximum_name).empty());
  CHECK_THROWS_AS(read_dai_tape(maximum_name), TapeFormatError);

  auto maximum_part = memory_file("MAXPART", {1});
  constexpr std::size_t kAddressLength = 11;
  maximum_part[kAddressLength] = 0xFF;
  maximum_part[kAddressLength + 1] = 0xFF;
  maximum_part[kAddressLength + 2] = dai_tape_check(std::vector<std::uint8_t>{0xFF, 0xFF});
  CHECK(is_dai_tape(maximum_part));
  const auto maximum_files = dai_tape_files(maximum_part);
  REQUIRE(maximum_files.size() == 1);
  CHECK(maximum_files[0].cut_short);
  CHECK(maximum_files[0].first.size() <= maximum_part.size());
}

TEST_CASE("DAI tape: bad checks and unknown kinds are rejected or counted", "[dai][tape][damage]") {
  auto bad = memory_file("BAD", {1, 2, 3});
  bad[3] ^= 0xFF;
  CHECK_FALSE(is_dai_tape(bad));
  CHECK_THROWS_AS(read_dai_tape(bad), TapeFormatError);

  auto data_check = memory_file("CHECK", {1, 2, 3});
  data_check[data_check.size() - 1] ^= 0x01;
  REQUIRE(is_dai_tape(data_check));
  const auto files = dai_tape_files(data_check);
  REQUIRE(files.size() == 1);
  CHECK(files[0].bad_checks == 1);
  CHECK_FALSE(files[0].cut_short);

  auto unknown = memory_file("UNKNOWN", {1});
  unknown[0] = '9';
  CHECK_FALSE(is_dai_tape(unknown));
  CHECK(dai_tape_files(unknown).empty());
  CHECK_THROWS_AS(read_dai_tape(unknown), TapeFormatError);
}

} // namespace vitrine::devices
