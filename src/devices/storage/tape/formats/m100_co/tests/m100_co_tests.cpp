// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/m100_co/m100_co_format.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <new>
#include <stdexcept>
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

namespace vitrine::devices {

TEST_CASE("Model 100 .co damage: every prefix through the first 300 bytes", "[m100_co][damage]") {
  const std::vector<std::uint8_t> file = {0x50, 0xC3, 0x03, 0x00, 0x51, 0xC3, 0xC9, 0x01, 0x02};
  for (std::size_t length = 0; length <= 300 && length <= file.size(); ++length) {
    INFO("prefix length " << length);
    const std::vector<std::uint8_t> cut(file.begin(), file.begin() + static_cast<std::ptrdiff_t>(length));
    const auto program = read_m100_program(cut);
    CHECK(program.has_value() == (length >= 9));
    bool accepted = false;
    bool format_error = false;
    try {
      const auto blocks = read_m100_co(cut, "damage.co");
      accepted = blocks.size() == 2;
    } catch (const TapeFormatError&) {
      format_error = true;
    } catch (const std::bad_alloc&) {
      FAIL("std::bad_alloc");
    } catch (const std::length_error&) {
      FAIL("std::length_error");
    } catch (const std::out_of_range&) {
      FAIL("std::out_of_range");
    } catch (const std::exception& error) {
      FAIL(error.what());
    } catch (...) {
      FAIL("unknown exception");
    }
    CHECK((accepted || format_error));
  }
}

TEST_CASE("Model 100 .co damage: load, start and length at their limits", "[m100_co][damage]") {
  const std::vector<std::uint8_t> largest = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  CHECK_FALSE(read_m100_program(largest).has_value());

  const std::vector<std::uint8_t> zero_length = {0, 0, 0, 0, 0, 0};
  CHECK_FALSE(read_m100_program(zero_length).has_value());

  const std::vector<std::uint8_t> zero_start = {0, 0, 1, 0, 0, 0, 'A'};
  const auto program = read_m100_program(zero_start);
  REQUIRE(program.has_value());
  CHECK(program->load == 0);
  CHECK(program->start == 0);
  CHECK(program->bytes.size() == 1);
  CHECK(program->bytes.front() == 'A');

  const std::vector<std::uint8_t> overflow = {0xFF, 0xFF, 2, 0, 0, 0, 'A', 'B'};
  CHECK_FALSE(read_m100_program(overflow).has_value());
}

TEST_CASE("Model 100 .co damage: hostile all-byte and empty inputs", "[m100_co][damage]") {
  for (const std::uint8_t value : {static_cast<std::uint8_t>(0), static_cast<std::uint8_t>(0xFF)}) {
    const std::vector<std::uint8_t> image(300, value);
    CHECK_FALSE(read_m100_program(image).has_value());
    CHECK_THROWS_AS(read_m100_co(image, "hostile.co"), TapeFormatError);
  }
  CHECK_FALSE(read_m100_program(std::vector<std::uint8_t>{}).has_value());
  CHECK_THROWS_AS(read_m100_co(std::vector<std::uint8_t>{}, "empty.co"), TapeFormatError);
}

TEST_CASE("Model 100 .co damage: Tandy and NEC tapes still make bounded blocks", "[m100_co][damage]") {
  const std::vector<std::uint8_t> file = {0x50, 0xC3, 0x03, 0x00, 0x51, 0xC3, 0xC9, 0x01, 0x02};
  for (const M100Tape tape : {M100Tape::Tandy, M100Tape::Nec}) {
    const auto blocks = read_m100_co(file, "bounded.co", tape);
    REQUIRE(blocks.size() == 2);
    CHECK_FALSE(blocks[0].periods.size() > 100000);
    CHECK_FALSE(blocks[1].periods.size() > 100000);
  }
}

TEST_CASE("Model 100 .co damage: matching lengths at 0 and 65535", "[m100_co][damage]") {
  std::vector<std::uint8_t> zero = {0, 0, 0, 0, 0, 0};
  CHECK_FALSE(read_m100_program(zero).has_value());

  std::vector<std::uint8_t> largest(6);
  largest[0] = 0;
  largest[1] = 0;
  largest[2] = 0xFF;
  largest[3] = 0xFF;
  largest[4] = 0;
  largest[5] = 0;
  CHECK_FALSE(read_m100_program(largest).has_value());
}

} // namespace vitrine::devices
