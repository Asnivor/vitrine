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
  CHECK(tape.words(0) == 3);
  CHECK(tape.words(1) == 0);
  CHECK(tape.just_gap(0, kStart - 5000, kStart));
  CHECK_FALSE(tape.just_gap(0, kStart - 5000, kStart + 1));
  CHECK(tape.next_word(0, kStart - 100, true) == 0);
  CHECK(tape.next_word(0, at, false) == 2);
  CHECK(tape.next_word(0, at, true) == HtiTape::kNone);
  CHECK(tape.next_word(0, kStart, false) == HtiTape::kNone);
  CHECK(tape.word(0, 1).bits == 0xA55A);

  // a shorter word over the second leaves room, which a word of zeros takes if it fits (it doesn't here)
  const HtiTape::Position second = kStart + HtiTape::word_length(0x0001);
  tape.write_word(0, second, 0x0000, true);
  REQUIRE(tape.words(0) == 3);
  CHECK(tape.find(0, second) == 1);
  CHECK(tape.word(0, 1).bits == 0x0000);
  CHECK(tape.find(0, second + 1) == HtiTape::kNone);

  // erasing from inside the first word takes all of it
  tape.write_gap(0, kStart + 10, second + 10);
  REQUIRE(tape.words(0) == 1);
  CHECK(tape.word(0, 0).bits == 0xFFFF);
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
  CHECK(again->same_words(tape));
  CHECK(again->words(0) == 3);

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

TEST_CASE("HTI tape: forward writes leave zero slacks but backward writes leave gaps", "[hti][capricorn]") {
  HtiTape forward;
  forward.write_word(0, kStart + 100000, 0xA55A, false);
  forward.write_word(0, kStart, 0xFFFF, true);

  // 0xFFFF has no zero bits, so it is 16 * 1083 tape units long.
  const HtiTape::Position end = kStart + 16 * HtiTape::kOneBit;
  const HtiTape::Position next = kStart + 100000;
  REQUIRE(forward.words(0) == 3);
  CHECK(forward.word(0, 0).position == kStart);
  CHECK(forward.word(0, 1).position == end);
  CHECK(forward.word(0, 1).bits == 0x0000);
  CHECK(forward.word(0, 2).position == next);

  HtiTape backward;
  backward.write_word(0, kStart + 100000, 0xA55A, false);
  backward.write_word(0, kStart, 0xFFFF, false);
  CHECK(backward.words(0) == 2);
  CHECK(backward.find(0, end) == HtiTape::kNone);
}

TEST_CASE("HTI tape: replacing and erasing a word are exact at word boundaries", "[hti][capricorn]") {
  HtiTape tape;
  tape.write_word(0, kStart, 0xFFFF, false);

  tape.write_word(0, kStart, 0x0001, false);
  CHECK(tape.words(0) == 1);
  CHECK(tape.word(0, 0).bits == 0x0001);

  const HtiTape::Position replaced_end = kStart + HtiTape::word_length(0x0001);
  // Reversed erasure bounds still erase the whole word covered by the range.
  tape.write_gap(0, replaced_end, kStart);
  CHECK(tape.words(0) == 0);
  CHECK(tape.just_gap(0, kStart - 100, kStart + 100));
}

TEST_CASE("HTI tape: a write sequence saved halfway continues alike", "[hti][capricorn]") {
  HtiTape first;
  first.write_word(0, kStart, 0x1234, true);
  first.write_word(1, kStart + HtiTape::kInch, 0x8001, false);

  const std::vector<std::uint8_t> snapshot = first.write();
  const auto restored = HtiTape::read(snapshot);
  REQUIRE(restored.has_value());
  HtiTape second = *restored;

  const HtiTape::Position later = kStart + 2 * HtiTape::kInch;
  first.write_word(0, later, 0xFEDC, true);
  second.write_word(0, later, 0xFEDC, true);
  CHECK(first.same_words(second));
  CHECK(first.words(0) == 2);
  CHECK(second.words(1) == 1);
}

TEST_CASE("HTI tape: an out-of-range word makes an image unreadable", "[hti][capricorn]") {
  std::vector<std::uint8_t> image(4 + 4 + 4 + 2 + 4 + 4, 0);
  image[0] = 'H';
  image[1] = 'T';
  image[2] = 'I';
  image[3] = '0';
  image[4] = 1;
  for (int i = 0; i < 4; ++i) {
    image[8 + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>((HtiTape::kLength + 1) >> (8 * i));
  }
  image[12] = 0;
  image[13] = 0;
  image[14] = 0xFF;
  image[15] = 0xFF;
  image[16] = 0xFF;
  image[17] = 0xFF;
  image[18] = 0xFF;
  image[19] = 0xFF;
  image[20] = 0xFF;
  image[21] = 0xFF;
  CHECK_FALSE(HtiTape::read(image).has_value());
}

TEST_CASE("HTI tape: every prefix of a round-tripped tape is bounded", "[hti][capricorn][damage]") {
  HtiTape tape;
  tape.write_word(0, kStart, 0x1234, true);
  tape.write_word(1, kStart + HtiTape::kInch, 0x8001, false);
  const auto image = tape.write();
  for (std::size_t length = 0; length <= image.size(); ++length) {
    const std::vector<std::uint8_t> cut(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(length));
    const auto result = HtiTape::read(cut);
    if (result.has_value()) {
      CHECK(result->words(0) <= 1);
      CHECK(result->words(1) <= 1);
    }
  }
}

TEST_CASE("HTI tape: empty and constant images have no track data", "[hti][capricorn][damage]") {
  CHECK_FALSE(HtiTape::read(std::vector<std::uint8_t>{}).has_value());
  CHECK_FALSE(HtiTape::read(std::vector<std::uint8_t>(300, 0)).has_value());
  CHECK_FALSE(HtiTape::read(std::vector<std::uint8_t>(300, 0xFF)).has_value());
}

TEST_CASE("HTI tape: overlapping writes and backwards offsets stay exact", "[hti][capricorn][damage]") {
  HtiTape tape;
  tape.write_word(0, kStart, 0xFFFF, false);
  tape.write_word(0, kStart, 0x0001, false);
  CHECK(tape.words(0) == 1);
  CHECK(tape.find(0, kStart) == 0);
  CHECK(tape.word(0, 0).bits == 0x0001);

  tape.write_gap(0, kStart + 100, kStart);
  CHECK(tape.just_gap(0, kStart - 100, kStart + 100));
  CHECK(tape.empty());
  CHECK(tape.next_word(0, kStart, true) == HtiTape::kNone);
  CHECK(tape.next_word(0, kStart, false) == HtiTape::kNone);
}
