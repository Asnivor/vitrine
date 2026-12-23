// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/bally_prg/bally_prg.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;

// The bytes on the tape, as a UART would receive them.
std::vector<std::uint8_t> decode(const devices::TapeBlock& block) {
  constexpr int kBetween = 1100; // half a cycle, in 3.5 MHz states
  std::vector<bool> bits;
  for (std::size_t index = 0; index < block.periods.size();) {
    const bool one = block.periods[index] < kBetween;
    bits.push_back(one);
    index += one ? 16 : 8;
  }
  std::vector<std::uint8_t> bytes;
  for (std::size_t index = 0; index + 9 < bits.size(); ++index) {
    if (bits[index]) {
      continue;
    }
    int byte = 0;
    for (std::size_t bit = 0; bit < 8; ++bit) {
      byte |= bits[index + 1 + bit] ? 1 << bit : 0;
    }
    bytes.push_back(static_cast<std::uint8_t>(byte));
    index += 9;
    CHECK(bits[index]);
  }
  return bytes;
}

} // namespace

TEST_CASE("Bally BASIC program as a tape", "[bally_prg]") {
  constexpr std::string_view kProgram = "10 t\"HELLO\"\r20 n10\r:p;j\r";
  const std::vector<std::uint8_t> image(kProgram.begin(), kProgram.end());
  const auto blocks = devices::read_bally_prg(image, "hello.prg");
  REQUIRE(blocks.size() == 1);
  CHECK(blocks[0].data == image);
  CHECK(decode(blocks[0]) == image);
}

TEST_CASE("What is no Bally BASIC program", "[bally_prg]") {
  CHECK_THROWS_AS(devices::read_bally_prg({}, "a.prg"), devices::TapeFormatError);
  CHECK_THROWS_AS(devices::read_bally_prg(std::vector<std::uint8_t>(100), "a.prg"), devices::TapeFormatError);
  CHECK_THROWS_AS(devices::read_bally_prg(std::vector<std::uint8_t>(0x10000, 0x0D), "a.prg"),
                  devices::TapeFormatError);
}
