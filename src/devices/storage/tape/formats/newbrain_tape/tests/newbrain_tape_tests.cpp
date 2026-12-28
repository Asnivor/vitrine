// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/newbrain_tape/newbrain_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine::devices;

// A block as the machine writes it.
std::vector<std::uint8_t> block(std::string_view data, std::uint8_t type) {
  std::vector<std::uint8_t> out = {0, static_cast<std::uint8_t>(data.size() & 0xFF),
                                   static_cast<std::uint8_t>(data.size() >> 8)};
  out.insert(out.end(), data.begin(), data.end());
  out.push_back(type);
  int sum = 0x3B;
  for (const std::uint8_t value : out) {
    sum += value;
  }
  out.push_back(static_cast<std::uint8_t>(sum & 0xFF));
  out.push_back(static_cast<std::uint8_t>((sum >> 8) & 0xFF));
  out.insert(out.end(), 9, std::uint8_t{0});
  return out;
}

std::vector<std::uint8_t> file() {
  auto image = block("prog", 0x81);
  const auto data = block("0123456789", 0x41);
  image.insert(image.end(), data.begin(), data.end());
  return image;
}

// The bits of a block's signal after its pilot: a 1 is four short half waves, a 0 two long ones.
std::vector<int> bits_of(const TapeBlock& tape) {
  constexpr std::size_t kPilotEnd = 1 + 8191;
  constexpr int kBetween = 78 * 14;
  std::vector<int> bits;
  std::size_t at = kPilotEnd;
  while (at + 1 < tape.periods.size()) {
    const bool one = tape.periods[at] < kBetween;
    bits.push_back(one ? 1 : 0);
    at += one ? 4 : 2;
  }
  return bits;
}

} // namespace

TEST_CASE("NewBrain tape files become the machine's signal", "[newbrain_tape]") {
  const auto image = file();
  REQUIRE(is_newbrain_tape(image));
  const auto blocks = read_newbrain_tape(image);
  REQUIRE(blocks.size() == 2);
  CHECK(blocks[0].info.front().second == "File: prog");
  CHECK(blocks[1].data.size() == 10);

  const auto bits = bits_of(blocks[1]);
  // a 1, and ten bits for each byte of the block and of the nine zeros after it
  const std::size_t bytes = 10 + 6 + 9;
  REQUIRE(bits.size() == 1 + bytes * 10);
  CHECK(bits[0] == 1);
  std::vector<std::uint8_t> read;
  for (std::size_t index = 0; index < bytes; ++index) {
    const std::size_t at = 1 + index * 10;
    int value = 0;
    for (std::size_t bit = 0; bit < 8; ++bit) {
      value = value * 2 + bits[at + bit];
    }
    read.push_back(static_cast<std::uint8_t>(value));
    CHECK(bits[at + 8] == 0);
    CHECK(bits[at + 9] == 1);
  }
  CHECK(read == block("0123456789", 0x41));
}

TEST_CASE("A NewBrain program from a disk becomes the tape of its SAVE", "[newbrain_tape]") {
  constexpr std::size_t kTextLength = 1100;
  std::vector<std::uint8_t> program = {0x0D, '1', '0', ' '};
  program.resize(kTextLength - 2, 'x');
  program.push_back(0x04);
  program.push_back(0x0D);
  CHECK_FALSE(is_newbrain_program(program));
  program.resize(9 * 128);
  REQUIRE(is_newbrain_program(program));
  const auto blocks = read_newbrain_program(program, "game.nbb");
  REQUIRE(blocks.size() == 3);
  CHECK(blocks[0].info.front().second == "File: game");
  CHECK(blocks[1].data.size() == 1024);
  CHECK(blocks[1].data.back() == 0x0D);
  REQUIRE(blocks[2].data.size() == kTextLength - 1024);
  CHECK(blocks[2].data[1] == 0x04);
  program[1] = 'x';
  CHECK_FALSE(is_newbrain_program(program));
  CHECK_THROWS_AS(read_newbrain_program(program, "game.nbb"), TapeFormatError);
}

TEST_CASE("NewBrain tape files are known by their first block's sum", "[newbrain_tape]") {
  auto image = file();
  image[4] ^= 1;
  CHECK_FALSE(is_newbrain_tape(image));
  CHECK_THROWS_AS(read_newbrain_tape(image), TapeFormatError);
  image = file();
  image[4 + 6 + 9 + 5] ^= 1; // in the second block
  CHECK(is_newbrain_tape(image));
  CHECK_THROWS_AS(read_newbrain_tape(image), TapeFormatError);
  CHECK_FALSE(is_newbrain_tape({}));
}

namespace vitrine::devices {

TEST_CASE("NewBrain tape rejects empty and uniform damaged input", "[newbrain_tape][damage]") {
  CHECK_FALSE(is_newbrain_tape({}));
  CHECK_THROWS_AS(read_newbrain_tape({}), TapeFormatError);
  CHECK_FALSE(is_newbrain_tape(std::vector<std::uint8_t>(300, 0)));
  CHECK_FALSE(is_newbrain_tape(std::vector<std::uint8_t>(300, 0xFF)));
  CHECK_THROWS_AS(read_newbrain_tape(std::vector<std::uint8_t>(300, 0xFF)), TapeFormatError);
}

TEST_CASE("NewBrain tape tolerates cuts after every leading byte", "[newbrain_tape][damage]") {
  const auto image = file();
  for (std::size_t length = 0; length <= 300 && length <= image.size(); ++length) {
    try {
      const auto blocks = read_newbrain_tape(std::span<const std::uint8_t>(image).first(length));
      CHECK(blocks.empty() == false);
    } catch (const TapeFormatError&) {
    } catch (const std::exception&) {
      FAIL_CHECK("NewBrain cut data threw an exception outside TapeFormatError");
    } catch (...) {
      FAIL_CHECK("NewBrain cut data threw a non-standard exception");
    }
  }
}

TEST_CASE("NewBrain tape handles zero and largest block lengths", "[newbrain_tape][damage]") {
  std::vector<std::uint8_t> zero_length = {0, 0, 0, 0x40};
  int sum = 0x3B;
  for (std::size_t index = 1; index < zero_length.size(); ++index) {
    const std::uint8_t value = zero_length[index];
    sum += value;
  }
  zero_length.push_back(static_cast<std::uint8_t>(sum & 0xFF));
  zero_length.push_back(static_cast<std::uint8_t>((sum >> 8) & 0xFF));
  zero_length.insert(zero_length.end(), 9, std::uint8_t{0});
  CHECK(is_newbrain_tape(zero_length));

  std::vector<std::uint8_t> largest = {0, 0xFF, 0xFF};
  largest.insert(largest.end(), 65535, 0xA5);
  largest.push_back(0x40);
  sum = 0x3B;
  for (std::size_t index = 1; index < largest.size(); ++index) {
    const std::uint8_t value = largest[index];
    sum += value;
  }
  largest.push_back(static_cast<std::uint8_t>(sum & 0xFF));
  largest.push_back(static_cast<std::uint8_t>((sum >> 8) & 0xFF));
  CHECK(is_newbrain_tape(largest));
}

TEST_CASE("NewBrain program padding and end marks must be complete", "[newbrain_tape][damage]") {
  std::vector<std::uint8_t> program(128, 0);
  program[0] = 0x0D;
  program[1] = '1';
  program[126] = 0x04;
  program[127] = 0x0D;
  CHECK(is_newbrain_program(program));

  program.resize(127);
  CHECK_FALSE(is_newbrain_program(program));
  CHECK_THROWS_AS(read_newbrain_program(program, "bad.nbb"), TapeFormatError);
  program.assign(128, 0);
  CHECK_FALSE(is_newbrain_program(program));
  CHECK_THROWS_AS(read_newbrain_program({}, "bad.nbb"), TapeFormatError);
}

} // namespace vitrine::devices
