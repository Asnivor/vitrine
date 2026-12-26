// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The HTI image of a DC100 cartridge: words written, written over and erased, and the file there and back.

#include "devices/storage/tape/formats/hti/hti_tape.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

namespace {

using vitrine::devices::HtiTape;

constexpr HtiTape::Position kStart = 80 * HtiTape::kInch;

} // namespace

TEST_CASE("HTI tape: a word is as long as its bits", "[hti][capricorn]") {
  CHECK(HtiTape::word_length(0x0000) == 16 * HtiTape::kZeroBit);
  CHECK(HtiTape::word_length(0xFFFF) == 16 * HtiTape::kOneBit);
  CHECK(HtiTape::word_length(0x8001) == 14 * HtiTape::kZeroBit + 2 * HtiTape::kOneBit);
}

TEST_CASE("HTI tape: words written, written over and erased", "[hti][capricorn]") {
  HtiTape tape;
  CHECK(tape.empty());
  HtiTape::Position at = kStart;
  for (const HtiTape::Word word : {HtiTape::Word{0x0001}, HtiTape::Word{0xA55A}, HtiTape::Word{0xFFFF}}) {
    tape.write_word(0, at, word, true);
    at += HtiTape::word_length(word);
  }
  CHECK(tape.track(0).size() == 3);
  CHECK(tape.track(1).empty());
  CHECK(tape.just_gap(0, kStart - 5000, kStart));
  CHECK_FALSE(tape.just_gap(0, kStart - 5000, kStart + 1));
  CHECK(tape.next_word(0, kStart - 100, true)->second == 0x0001);
  CHECK(tape.next_word(0, at, false)->second == 0xFFFF);
  CHECK(tape.next_word(0, at, true) == tape.track(0).end());
  CHECK(tape.next_word(0, kStart, false) == tape.track(0).end());

  // a shorter word over the second leaves room, which a word of zeros takes if it fits (it doesn't here)
  const HtiTape::Position second = kStart + HtiTape::word_length(0x0001);
  tape.write_word(0, second, 0x0000, true);
  CHECK(tape.track(0).size() == 3);
  CHECK(tape.track(0).find(second)->second == 0x0000);

  // erasing from inside the first word takes all of it
  tape.write_gap(0, kStart + 10, second + 10);
  CHECK(tape.track(0).size() == 1);
  CHECK(tape.track(0).begin()->second == 0xFFFF);
}

TEST_CASE("HTI tape: the file there and back", "[hti][capricorn]") {
  HtiTape tape;
  tape.write_word(0, kStart, 0x0001, true);
  tape.write_word(0, kStart + HtiTape::word_length(0x0001), 0x1234, true);
  tape.write_word(0, kStart + 10 * HtiTape::kInch, 0xBEEF, true);
  tape.write_word(1, kStart, 0x8000, true);
  const std::vector<std::uint8_t> image = tape.write();
  REQUIRE(image.size() == 4 + (8 + 4) + (8 + 2) + 4 + (8 + 2) + 4);
  CHECK(image[0] == 'H');
  CHECK(image[3] == '0');
  const auto again = HtiTape::read(image);
  REQUIRE(again.has_value());
  CHECK((again->track(0) == tape.track(0)));
  CHECK((again->track(1) == tape.track(1)));

  // a blank cartridge is the magic and two ends of track
  const std::vector<std::uint8_t> blank = HtiTape().write();
  CHECK(blank.size() == 12);
  CHECK(HtiTape::read(blank).has_value());
  CHECK_FALSE(HtiTape::read(std::vector<std::uint8_t>{'H', 'T', 'I', '1', 0, 0, 0, 0}).has_value());
  CHECK_FALSE(HtiTape::read(std::vector<std::uint8_t>(image.begin(), image.end() - 3)).has_value());
}

TEST_CASE("HTI tape: the holes at both ends", "[hti][capricorn]") {
  CHECK(HtiTape::next_hole(kStart, false) == 72 * HtiTape::kInch);
  CHECK(HtiTape::next_hole(kStart, true) == 1752 * HtiTape::kInch);
  CHECK_FALSE(HtiTape::next_hole(1800 * HtiTape::kInch, true).has_value());
  CHECK_FALSE(HtiTape::next_hole(HtiTape::kInch, false).has_value());
}
