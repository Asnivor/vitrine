// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/m100_co/m100_co_format.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using namespace vitrine::devices;

namespace {

// The bytes after a block's sync byte, as the ROM reads them: a long cycle, then eight bits.
std::vector<std::uint8_t> bytes_of(const TapeBlock& block) {
  constexpr std::size_t kLeaderBits = 513 * 8;
  constexpr int kLong = 1000;
  std::vector<bool> bits;
  for (std::size_t at = 1; at + 1 < block.periods.size(); at += 2) {
    bits.push_back(block.periods[at] < kLong);
  }
  std::vector<std::uint8_t> bytes;
  for (std::size_t at = kLeaderBits; at + 9 <= bits.size(); at += 9) {
    CHECK_FALSE(bits[at]);
    int value = 0;
    for (std::size_t bit = 1; bit <= 8; ++bit) {
      value = value * 2 + (bits[at + bit] ? 1 : 0);
    }
    bytes.push_back(static_cast<std::uint8_t>(value));
  }
  return bytes;
}

} // namespace

TEST_CASE("Model 100 .co: a tape as CSAVEM makes it", "[m100_co]") {
  const std::vector<std::uint8_t> file = {0x50, 0xC3, 0x03, 0x00, 0x51, 0xC3, 0xC9, 0x01, 0x02};
  const auto blocks = read_m100_co(file, "games/Cross Chase.co");
  REQUIRE(blocks.size() == 2);
  const auto header = bytes_of(blocks[0]);
  REQUIRE(header.size() == 1 + 6 + 10 + 1 + 20);
  CHECK(std::vector<std::uint8_t>(header.begin(), header.begin() + 13) ==
        std::vector<std::uint8_t>{0xD0, 'C', 'R', 'O', 'S', 'S', 'C', 0x50, 0xC3, 0x03, 0x00, 0x51, 0xC3});
  int sum = 0;
  for (std::size_t at = 1; at < 18; ++at) {
    sum += header[at];
  }
  CHECK((sum & 0xFF) == 0);
  const auto data = bytes_of(blocks[1]);
  CHECK(std::vector<std::uint8_t>(data.begin(), data.begin() + 5) ==
        std::vector<std::uint8_t>{0x8D, 0xC9, 0x01, 0x02, 0x34});
}

TEST_CASE("PC-8201 .co: a tape as BSAVE makes it", "[m100_co]") {
  const std::vector<std::uint8_t> file = {0x50, 0xC3, 0x01, 0x00, 0x50, 0xC3, 0xC9};
  const auto blocks = read_m100_co(file, "a.co", M100Tape::Nec);
  REQUIRE(blocks.size() == 2);
  // A 0 is two long cycles and a 1 four short ones. After the pilots, each byte has a start bit, its bits from the
  // lowest, and two stop bits.
  constexpr int kLong = 1000;
  const auto& periods = blocks[1].periods;
  std::vector<bool> bits;
  for (std::size_t at = 1; at + 8 <= periods.size();) {
    const bool one = periods[at] < kLong;
    bits.push_back(one);
    at += one ? 8 : 4;
  }
  std::size_t at = 0;
  while (!bits[at]) {
    ++at;
  }
  CHECK(at == 3000);
  while (bits[at]) {
    ++at;
  }
  CHECK(at == 3600);
  const std::vector<bool> first(bits.begin() + 3600, bits.begin() + 3611);
  CHECK(first == std::vector<bool>{false, true, false, true, true, false, false, false, true, true, true}); // &8D
}

TEST_CASE("Model 100 .co: a file that isn't one is refused", "[m100_co]") {
  CHECK_FALSE(read_m100_program(std::vector<std::uint8_t>{'1', '0', ' ', 'R', 'E', 'M', ' '}).has_value());
  CHECK_THROWS_AS(read_m100_co(std::vector<std::uint8_t>{0, 0x80, 9, 0, 0, 0, 1}, "x.co"), TapeFormatError);
}
