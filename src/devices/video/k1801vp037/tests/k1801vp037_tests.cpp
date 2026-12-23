// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/k1801vp037/k1801vp037.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

using vitrine::devices::K1801Vp037;

namespace {
std::vector<K1801Vp037::Word> words_until(K1801Vp037& chip, int clock) {
  std::vector<K1801Vp037::Word> words;
  chip.run_to(clock, [&](const K1801Vp037::Word& word) { words.push_back(word); });
  return words;
}
} // namespace

TEST_CASE("1801VP1-037: the picture's words, the scroll register and the small screen", "[k1801vp037]") {
  K1801Vp037 chip;
  chip.power_on();
  chip.write_scroll(01330);
  constexpr int kFirst = K1801Vp037::kBlankLines * K1801Vp037::kLineClocks + K1801Vp037::kBlankClocks;
  CHECK(words_until(chip, kFirst + 3).empty());
  const auto first = words_until(chip, kFirst + 4);
  REQUIRE(first.size() == 1);
  CHECK(first[0].address == 0);
  CHECK(first[0].shown);
  const auto rest = words_until(chip, K1801Vp037::kFrameClocks);
  REQUIRE(rest.size() == 256 * 32 - 1);
  CHECK(rest.back().address == 0x3FFE);
  CHECK(rest.back().line == 255);

  // Scrolled by one line. A change after the counter was loaded waits a frame, the small screen doesn't.
  chip.begin_frame();
  chip.write_scroll(01331);
  words_until(chip, K1801Vp037::kFrameClocks / 2);
  chip.write_scroll(0400);
  const auto second = words_until(chip, K1801Vp037::kFrameClocks);
  CHECK(second.back().address == 0x3E);
  CHECK_FALSE(second.back().shown);
  CHECK(chip.scroll() == 0);
}

TEST_CASE("1801VP1-037: the processor's turns", "[k1801vp037]") {
  // One turn in 4 clocks of 3 MHz, or in 5 1/3 of 4 MHz.
  CHECK(K1801Vp037::reply_at_3_mhz(3) == 11);
  CHECK(K1801Vp037::reply_at_3_mhz(4) == 19);
  CHECK(K1801Vp037::reply_at_3_mhz(11) == 19);
  std::int64_t strobe = 0;
  constexpr int kAccesses = 300;
  for (int count = 0; count < kAccesses; ++count) {
    strobe = K1801Vp037::reply_at_4_mhz(strobe);
  }
  CHECK(strobe % 2 == 1);
  CHECK(K1801Vp037::clock_at_4_mhz(8'000'000) - K1801Vp037::clock_at_4_mhz(0) == K1801Vp037::kClockHz);
  CHECK(K1801Vp037::clock_at_3_mhz(6'000'000) - K1801Vp037::clock_at_3_mhz(0) == K1801Vp037::kClockHz);
}
