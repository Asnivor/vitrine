// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/compress.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

using namespace vitrine;
using namespace vitrine::devices;

namespace {

void put16(std::vector<std::uint8_t>& bytes, std::uint16_t value) {
  bytes.push_back(static_cast<std::uint8_t>(value));
  bytes.push_back(static_cast<std::uint8_t>(value >> 8));
}

void put32(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
  put16(bytes, static_cast<std::uint16_t>(value));
  put16(bytes, static_cast<std::uint16_t>(value >> 16));
}

std::vector<std::uint8_t> csw_v1(std::uint16_t sample_rate, std::uint8_t flags,
                                 const std::vector<std::uint8_t>& pulses) {
  std::vector<std::uint8_t> bytes{'C', 'o', 'm', 'p', 'r', 'e', 's', 's', 'e', 'd',  ' ', 'S', 'q',
                                  'u', 'a', 'r', 'e', ' ', 'W', 'a', 'v', 'e', 0x1A, 1,   1};
  put16(bytes, sample_rate);
  bytes.push_back(1); // RLE
  bytes.push_back(flags);
  bytes.insert(bytes.end(), {0, 0, 0});
  bytes.insert(bytes.end(), pulses.begin(), pulses.end());
  return bytes;
}

std::vector<std::uint8_t> csw_v2(std::uint32_t sample_rate, std::uint32_t pulse_count, std::uint8_t compression,
                                 std::uint8_t flags, std::uint8_t extension_length,
                                 const std::vector<std::uint8_t>& stream) {
  std::vector<std::uint8_t> bytes{'C', 'o', 'm', 'p', 'r', 'e', 's', 's', 'e', 'd',  ' ', 'S', 'q',
                                  'u', 'a', 'r', 'e', ' ', 'W', 'a', 'v', 'e', 0x1A, 2,   1};
  put32(bytes, sample_rate);
  put32(bytes, pulse_count);
  bytes.push_back(compression);
  bytes.push_back(flags);
  bytes.push_back(extension_length);
  bytes.resize(0x34, 0);
  if (extension_length != 0) {
    bytes.insert(bytes.end(), extension_length, 'X');
  }
  bytes.insert(bytes.end(), stream.begin(), stream.end());
  return bytes;
}

std::vector<std::uint8_t> rle_stream(const std::vector<std::uint32_t>& pulses) {
  std::vector<std::uint8_t> stream;
  for (const std::uint32_t samples : pulses) {
    if (samples >= 1 && samples <= 255) {
      stream.push_back(static_cast<std::uint8_t>(samples));
    } else {
      stream.push_back(0);
      put32(stream, samples);
    }
  }
  return stream;
}

} // namespace

TEST_CASE("CSW v1.01 RLE pulses use the running sample-time fraction", "[csw]") {
  const std::vector<std::uint8_t> pulses{10, 20, 10, 40, 20, 20, 10, 30};
  const auto bytes = csw_v1(44100, 0, pulses);
  CHECK(is_csw(bytes));
  const auto blocks = read_csw(bytes);
  REQUIRE(blocks.size() == 1);
  REQUIRE(blocks[0].periods.size() == pulses.size() + 1);
  std::int64_t sample_total = 0;
  std::int64_t emitted = 0;
  for (std::size_t i = 0; i < pulses.size(); ++i) {
    sample_total += pulses[i];
    const std::int64_t at = sample_total * 3'500'000 / 44100;
    CHECK(blocks[0].periods[i] == at - emitted);
    emitted = at;
  }
  CHECK(blocks[0].periods.back() == 350'000);
  CHECK(blocks[0].initial_level == false);
}

TEST_CASE("CSW v1.01 decodes zero-plus-32-bit long pulses", "[csw]") {
  std::vector<std::uint8_t> stream;
  stream.push_back(100);
  stream.push_back(0);
  put32(stream, 10000);
  stream.push_back(5);
  const auto bytes = csw_v1(44100, 1, stream);
  const auto blocks = read_csw(bytes);
  REQUIRE(blocks.size() == 1);
  REQUIRE(blocks[0].periods.size() == 4);
  CHECK(blocks[0].periods[0] == 100 * 3'500'000 / 44100);
  // The long pulse is a pulse of its own (10,000 samples), not a running total; the carried fraction allows one
  // T-state either way.
  CHECK(std::abs(blocks[0].periods[1] - 10000LL * 3'500'000 / 44100) <= 1);
  CHECK(blocks[0].levels[0] == 1);
  CHECK(blocks[0].initial_level == true);
}

TEST_CASE("CSW v2 RLE and Z-RLE decode pulse counts, extensions and polarity", "[csw]") {
  const std::vector<std::uint32_t> pulses{10, 20, 10000, 18, 9, 70000, 9, 18};
  const auto rle = rle_stream(pulses);
  for (const std::uint8_t compression : {static_cast<std::uint8_t>(1), static_cast<std::uint8_t>(2)}) {
    const auto stream = compression == 1 ? rle : *zlib_deflate(rle);
    const auto bytes = csw_v2(44100, static_cast<std::uint32_t>(pulses.size()), compression, 1, 4, stream);
    INFO("compression " << static_cast<int>(compression));
    const auto blocks = read_csw(bytes);
    REQUIRE(blocks.size() == 1);
    REQUIRE(blocks[0].periods.size() == pulses.size() + 1);
    CHECK(blocks[0].initial_level == true);
    std::int64_t sample_total = 0;
    std::int64_t emitted = 0;
    for (std::size_t i = 0; i < pulses.size(); ++i) {
      sample_total += pulses[i];
      const std::int64_t at = sample_total * 3'500'000 / 44100;
      CHECK(blocks[0].periods[i] == at - emitted);
      emitted = at;
    }
  }
}

TEST_CASE("CSW malformed input is rejected rather than crashing", "[csw]") {
  CHECK_FALSE(is_csw(std::vector<std::uint8_t>{'B', 'A', 'D', '!'}));
  CHECK_THROWS_AS(read_csw(std::vector<std::uint8_t>{'B', 'A', 'D', '!'}), TapeFormatError);

  auto unknown = csw_v1(44100, 0, {10});
  unknown[0x1B] = 3;
  CHECK_THROWS_AS(read_csw(unknown), TapeFormatError);

  auto bad_z = csw_v2(44100, 1, 2, 0, 0, {1, 2, 3, 4});
  CHECK_THROWS_AS(read_csw(bad_z), TapeFormatError);

  auto truncated = csw_v2(44100, 2, 1, 0, 0, {10});
  CHECK_NOTHROW(read_csw(truncated));

  // The pulse-count field lies about 0xFFFFFFFF pulses.
  auto huge = csw_v2(44100, 0xFFFFFFFFu, 1, 0, 0, {});
  CHECK_THROWS_AS(read_csw(huge), TapeFormatError);
}
