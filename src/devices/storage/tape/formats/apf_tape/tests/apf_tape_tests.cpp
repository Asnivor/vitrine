// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/apf_tape/apf_tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

using namespace vitrine;

// The bytes after the leader, as the machine would tell them.
std::vector<std::uint8_t> decode(const devices::TapeBlock& block) {
  constexpr int kBetweenZeroAndOne = 2600; // a whole cycle, in 3.5 MHz states
  std::vector<std::uint8_t> bytes;
  bool leader = true;
  int bits = 0;
  std::uint8_t byte = 0;
  for (std::size_t index = 1; index + 1 < block.periods.size(); index += 2) {
    const bool one = block.periods[index] + block.periods[index + 1] > kBetweenZeroAndOne;
    if (leader) {
      leader = one;
      continue;
    }
    byte = static_cast<std::uint8_t>(byte << 1 | (one ? 1 : 0));
    if (++bits == 8) {
      bytes.push_back(byte);
      bits = 0;
    }
  }
  return bytes;
}

std::vector<std::uint8_t> block_with_sum(std::size_t size) {
  std::vector<std::uint8_t> bytes(size);
  std::uint8_t sum = 0;
  for (std::size_t index = 0; index + 1 < size; ++index) {
    bytes[index] = static_cast<std::uint8_t>(index * 5 + 3);
    sum = static_cast<std::uint8_t>(sum + bytes[index]);
  }
  bytes.back() = sum;
  return bytes;
}

} // namespace

TEST_CASE("APF tape: a .cas with its sum", "[apf_tape]") {
  const auto image = block_with_sum(0x1E00);
  const auto blocks = devices::read_apf_tape(image, "game.cas");
  REQUIRE(blocks.size() == 1);
  CHECK(blocks[0].data == image);
  CHECK(decode(blocks[0]) == image);
}

TEST_CASE("APF tape: a file without the sum gets one", "[apf_tape]") {
  auto image = block_with_sum(0x1E00);
  const std::uint8_t sum = image.back();
  image.pop_back();
  const auto played = decode(devices::read_apf_tape(image, "game.cpf").front());
  REQUIRE(played.size() == 0x1E00);
  CHECK(played.back() == sum);
}

TEST_CASE("APF tape: an .apt has a leader and leftovers", "[apf_tape]") {
  const auto block = block_with_sum(0x1E00);
  std::vector<std::uint8_t> image(1000, 0xFF);
  image.push_back(0xFE);
  image.insert(image.end(), block.begin(), block.end());
  image.insert(image.end(), 200, 0x55);
  CHECK(decode(devices::read_apf_tape(image, "GAME.APT").front()) == block);
  CHECK_THROWS_AS(devices::read_apf_tape(block, "game.apt"), devices::TapeFormatError);
}

TEST_CASE("APF tape: other sizes are refused", "[apf_tape]") {
  CHECK_THROWS_AS(devices::read_apf_tape(std::vector<std::uint8_t>(100), "a.cas"), devices::TapeFormatError);
  CHECK_THROWS_AS(devices::read_apf_tape(std::vector<std::uint8_t>(0x8000), "a.cas"), devices::TapeFormatError);
}
