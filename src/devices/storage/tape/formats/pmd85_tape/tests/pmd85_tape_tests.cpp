// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/pmd85_tape/pmd85_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine::devices;
using Bytes = std::vector<std::uint8_t>;

std::uint8_t sum(const Bytes& bytes, std::size_t from) {
  return static_cast<std::uint8_t>(std::accumulate(bytes.begin() + static_cast<std::ptrdiff_t>(from), bytes.end(), 0u));
}

Bytes header(std::uint8_t number, std::string_view name, std::size_t length) {
  Bytes out(16, 0xFF);
  out.insert(out.end(), 16, 0);
  out.insert(out.end(), 16, 0x55);
  const auto last = static_cast<std::uint16_t>(length - 1);
  out.insert(out.end(), {number, '?', 0x00, 0x10, static_cast<std::uint8_t>(last & 0xFF),
                         static_cast<std::uint8_t>(last >> 8)});
  for (std::size_t index = 0; index < 8; ++index) {
    out.push_back(static_cast<std::uint8_t>(index < name.size() ? name[index] : ' '));
  }
  out.push_back(sum(out, 48));
  return out;
}

Bytes body(Bytes data) {
  data.push_back(sum(data, 0));
  return data;
}

void append(Bytes& out, const Bytes& block, bool with_length) {
  if (with_length) {
    out.push_back(static_cast<std::uint8_t>(block.size() & 0xFF));
    out.push_back(static_cast<std::uint8_t>(block.size() >> 8));
  }
  out.insert(out.end(), block.begin(), block.end());
}

// The level a time into the block, in 3.5 MHz T-states.
bool level_at(const TapeBlock& block, double time) {
  double end = 0;
  for (std::size_t index = 0; index < block.periods.size(); ++index) {
    end += block.periods[index];
    if (time < end) {
      return block.levels[index] != 0;
    }
  }
  return false;
}

double seconds(const TapeBlock& block) {
  return static_cast<double>(std::accumulate(block.periods.begin(), block.periods.end(), std::int64_t{0})) / 3.5e6;
}

} // namespace

TEST_CASE("PMD 85 tapes are read the same with and without their blocks' lengths", "[pmd85_tape]") {
  for (const bool with_lengths : {true, false}) {
    INFO((with_lengths ? "ptp" : "pmd"));
    Bytes image;
    append(image, header(0x03, "GAME", 4), with_lengths);
    append(image, body({1, 2, 3, 4}), with_lengths);
    append(image, {9, 8, 7}, with_lengths); // read by the game's own loader
    append(image, header(0x1A, "OTHER", 2), with_lengths);
    append(image, body({5, 6}), with_lengths);
    CHECK(is_pmd85_tape(image));
    const auto blocks = read_pmd85_tape(image);
    REQUIRE(blocks.size() == 5);
    CHECK(blocks[0].header);
    CHECK(blocks[1].data == Bytes{1, 2, 3, 4, 10});
    CHECK(blocks[2].data == Bytes{9, 8, 7});
    CHECK(blocks[3].header);
    CHECK(blocks[4].data == Bytes{5, 6, 11});
    const auto tape = pmd85_tape(image, Pmd85TapeKind::kPmd85);
    REQUIRE(tape.size() == 2);
    CHECK(tape[0].info.front().second == "03 GAME");
    CHECK(tape[1].info.front().second == "1A OTHER");
  }
}

TEST_CASE("A PMD 85 header that has lost its first bytes gets them back", "[pmd85_tape]") {
  Bytes image = header(0, "GAME", 2);
  append(image, body({1, 2}), false);
  const Bytes cut(image.begin() + 16, image.end());
  CHECK(is_pmd85_tape(cut));
  CHECK(read_pmd85_tape(cut).front().data == header(0, "GAME", 2));
  CHECK_FALSE(is_pmd85_tape(Bytes(100, 0)));
  CHECK_THROWS_AS(read_pmd85_tape(Bytes(100, 0)), TapeFormatError);
  CHECK_THROWS_AS(read_pmd85_tape({}), TapeFormatError);
}

TEST_CASE("PMD 85 bytes are phase encoded at 1200 baud", "[pmd85_tape]") {
  Bytes image = header(0, "A", 1);
  append(image, body({0xFF}), false);
  const auto tape = pmd85_tape(image, Pmd85TapeKind::kPmd85);
  REQUIRE(tape.size() == 1);
  // the leaders (2.8 s and 0.5 s), 65 bytes of 11 bits, the tail and the gap
  CHECK(seconds(tape[0]) == Catch::Approx(2.8 + 0.5 + 65 * 11 / 1200.0 + 0.2 + 1.5).epsilon(0.001));
  const auto bit = [&](int index) {
    const double middle = (3360 + index + 0.75) * 3.5e6 / 1200;
    return level_at(tape[0], middle);
  };
  CHECK(bit(-1));       // the leader is of 1s, which end high
  CHECK_FALSE(bit(0));  // the start bit
  CHECK(bit(1));        // &FF
  CHECK(bit(10));       // the second stop bit
  CHECK_FALSE(bit(11)); // the next start bit
}

TEST_CASE("The MATO's tapes have pulses of two lengths", "[pmd85_tape]") {
  Bytes image = header(0, "A", 1);
  append(image, body({0x01}), false);
  const auto tape = pmd85_tape(image, Pmd85TapeKind::kMato);
  REQUIRE(tape.size() == 1);
  CHECK(tape[0].levels.front() == 1);
  CHECK(tape[0].periods[0] == Catch::Approx(619 * 3.5 / 2.048).margin(1.5));
  CHECK(tape[0].periods[1] == Catch::Approx(1211 * 3.5 / 2.048).margin(1.5));
  // after the 510 zeros, the 1 before the synchronising byte
  CHECK(tape[0].periods[1020] == Catch::Approx(1830 * 3.5 / 2.048).margin(1.5));
}

TEST_CASE("PMD 85 streams stay bounded when cut at every leading byte", "[pmd85_tape][damage]") {
  Bytes image = header(0x03, "GAME", 4);
  append(image, body(std::vector<std::uint8_t>(250, 0x5A)), false);

  for (std::size_t length = 0; length <= 300; ++length) {
    const Bytes cut(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(std::min(length, image.size())));
    INFO("cut length " << cut.size());
    if (!is_pmd85_tape(cut)) {
      CHECK_THROWS_AS(read_pmd85_tape(cut), TapeFormatError);
    } else {
      const auto blocks = read_pmd85_tape(cut);
      REQUIRE_FALSE(blocks.empty());
      CHECK(blocks.front().header);
    }
  }
}

TEST_CASE("PMD 85 PTP block lengths of zero and 0xffff are rejected", "[pmd85_tape][damage]") {
  const Bytes zero = {0, 0};
  CHECK_FALSE(is_pmd85_tape(zero));
  CHECK_THROWS_AS(read_pmd85_tape(zero), TapeFormatError);

  Bytes largest = {0xFF, 0xFF};
  largest.insert(largest.end(), 300, 0);
  CHECK_FALSE(is_pmd85_tape(largest));
  CHECK_THROWS_AS(read_pmd85_tape(largest), TapeFormatError);

  const Bytes length_one = {1, 0, 0};
  CHECK_FALSE(is_pmd85_tape(length_one));
  CHECK_THROWS_AS(read_pmd85_tape(length_one), TapeFormatError);
}

TEST_CASE("PMD 85 header length fields remain bounded at zero and 0xffff", "[pmd85_tape][damage]") {
  Bytes zero_length = header(0, "ZERO", 1);
  append(zero_length, body({0x11}), false);
  REQUIRE(is_pmd85_tape(zero_length));
  const auto zero_blocks = read_pmd85_tape(zero_length);
  REQUIRE_FALSE(zero_blocks.empty());
  CHECK(zero_blocks.front().header);

  Bytes largest_length = header(0, "LARGE", 65536);
  append(largest_length, body({0x22}), false);
  REQUIRE(is_pmd85_tape(largest_length));
  const auto largest_blocks = read_pmd85_tape(largest_length);
  REQUIRE_FALSE(largest_blocks.empty());
  CHECK(largest_blocks.front().header);
}

TEST_CASE("PMD 85 uniform and empty images are rejected", "[pmd85_tape][damage]") {
  const Bytes ff(300, 0xFF);
  CHECK_FALSE(is_pmd85_tape(ff));
  CHECK_THROWS_AS(read_pmd85_tape(ff), TapeFormatError);
  const Bytes zero(300, 0);
  CHECK_FALSE(is_pmd85_tape(zero));
  CHECK_THROWS_AS(read_pmd85_tape(zero), TapeFormatError);
  CHECK_FALSE(is_pmd85_tape({}));
  CHECK_THROWS_AS(read_pmd85_tape({}), TapeFormatError);
}
