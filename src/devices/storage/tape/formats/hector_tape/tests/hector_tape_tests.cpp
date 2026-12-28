// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/hector_tape/hector_tape.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

TEST_CASE("Hector .k7/.cin tapes become pulse blocks", "[hector][hector_tape]") {
  using vitrine::devices::read_hector_tape;
  // One block of two bytes: length 2, then 0x55 and 0xAA.
  const std::uint8_t image[]{2, 0x55, 0xAA};
  const auto k7 = read_hector_tape(image, "game.k7");
  const auto cin = read_hector_tape(image, "game.cin");
  REQUIRE(!k7.empty());
  CHECK(k7.front().periods == cin.front().periods);
  CHECK(k7.front().periods.size() == k7.front().levels.size());
  CHECK(!k7.front().periods.empty());
  int total = 0;
  for (const int period : k7.front().periods) {
    CHECK(period > 0);
    total += period;
  }
  CHECK(total > 100000); // the long synchronising tone alone is 764 cycles of about 1.7 ms
  CHECK(k7.front().data == std::vector<std::uint8_t>({2, 0x55, 0xAA}));
  // A truncated block is an error.
  const std::uint8_t bad[]{5, 0x00};
  CHECK_THROWS_AS(read_hector_tape(bad, "bad.k7"), vitrine::devices::TapeFormatError);
}

TEST_CASE("Hector .for tapes are 822-byte blocks", "[hector][hector_tape]") {
  using vitrine::devices::read_hector_tape;
  const std::vector<std::uint8_t> image(822, 0x3C);
  const auto blocks = read_hector_tape(image, "screen.for");
  REQUIRE(blocks.size() == 2);
  CHECK(blocks.front().data.size() == 822);
  CHECK(!blocks.front().periods.empty());
  const std::uint8_t short_image[10]{};
  CHECK_THROWS_AS(read_hector_tape(short_image, "bad.for"), vitrine::devices::TapeFormatError);
  CHECK_THROWS_AS(read_hector_tape(image, "other.bin"), vitrine::devices::TapeFormatError);
}

TEST_CASE("Hector .k7/.cin: every first-byte cut is bounded", "[hector][hector_tape][damage]") {
  using vitrine::devices::read_hector_tape;
  using vitrine::devices::TapeFormatError;
  const std::vector<std::uint8_t> image{2, 0x55, 0xAA};
  for (std::size_t length = 0; length <= image.size(); ++length) {
    const std::vector<std::uint8_t> cut(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(length));
    try {
      const auto blocks = read_hector_tape(cut, "cut.k7");
      CHECK_FALSE(blocks.empty());
    } catch (const TapeFormatError&) {
    } catch (...) {
      FAIL("Hector .k7 reading a cut raised an exception other than TapeFormatError");
    }
  }
}

TEST_CASE("Hector .for: cuts in header and block data are rejected", "[hector][hector_tape][damage]") {
  using vitrine::devices::read_hector_tape;
  using vitrine::devices::TapeFormatError;
  const std::vector<std::uint8_t> image(822, 0x3C);
  for (std::size_t length = 0; length <= 300; ++length) {
    const std::vector<std::uint8_t> cut(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(length));
    CHECK_THROWS_AS(read_hector_tape(cut, "cut.for"), TapeFormatError);
  }
  CHECK_THROWS_AS(read_hector_tape(std::vector<std::uint8_t>(821, 0), "cut.for"), TapeFormatError);
  CHECK_NOTHROW(read_hector_tape(image, "whole.for"));
}

TEST_CASE("Hector .k7: a zero length means exactly 256 bytes", "[hector][hector_tape][damage]") {
  using vitrine::devices::read_hector_tape;
  std::vector<std::uint8_t> image;
  image.push_back(0);
  image.insert(image.end(), 256, 0xA5);
  const auto blocks = read_hector_tape(image, "length-zero.k7");
  REQUIRE(blocks.size() == 1);
  CHECK(blocks.front().data.size() == 257);
}

TEST_CASE("Hector .k7: a 255-byte block cut short throws", "[hector][hector_tape][damage]") {
  using vitrine::devices::read_hector_tape;
  std::vector<std::uint8_t> image;
  image.push_back(255);
  image.insert(image.end(), 254, 0x5A);
  CHECK_THROWS_AS(read_hector_tape(image, "cut.k7"), vitrine::devices::TapeFormatError);
}

TEST_CASE("Hector: empty and constant files behave without allocation faults", "[hector][hector_tape][damage]") {
  using vitrine::devices::read_hector_tape;
  const auto empty = read_hector_tape(std::vector<std::uint8_t>{}, "empty.k7");
  REQUIRE(empty.size() == 1);
  CHECK(empty.front().type == vitrine::devices::TapeBlockType::DirectRecording);
  CHECK_THROWS_AS(read_hector_tape(std::vector<std::uint8_t>{}, "unknown"), vitrine::devices::TapeFormatError);
  CHECK_THROWS_AS(read_hector_tape(std::vector<std::uint8_t>(300, 0), "cut.k7"), vitrine::devices::TapeFormatError);
  CHECK_THROWS_AS(read_hector_tape(std::vector<std::uint8_t>(300, 0xFF), "cut.k7"), vitrine::devices::TapeFormatError);
  CHECK_NOTHROW(read_hector_tape(std::vector<std::uint8_t>(822, 0), "screen.for"));
  CHECK_NOTHROW(read_hector_tape(std::vector<std::uint8_t>(822, 0xFF), "screen.for"));
}

TEST_CASE("Hector: unsupported names and Forth block multiples are distinct", "[hector][hector_tape][damage]") {
  using vitrine::devices::read_hector_tape;
  CHECK_THROWS_AS(read_hector_tape(std::vector<std::uint8_t>(822, 0), "screen.bin"), vitrine::devices::TapeFormatError);
  CHECK_THROWS_AS(read_hector_tape(std::vector<std::uint8_t>(823, 0), "screen.for"), vitrine::devices::TapeFormatError);
  CHECK_THROWS_AS(read_hector_tape(std::vector<std::uint8_t>{0, 0, 0}, "screen.for"),
                  vitrine::devices::TapeFormatError);
}
