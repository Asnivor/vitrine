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
