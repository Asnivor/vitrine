// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/sc01a/sc01a.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

using vitrine::devices::Sc01a;

namespace {

constexpr int kClockHz = 720'000;
constexpr std::uint8_t kSilence = 0x3F;

// Our own sounds (tests/roms/k28o/data.py): the even ones are buzzes, the odd ones hisses.
std::vector<std::uint8_t> our_phonemes() {
  std::ifstream in(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/roms/k28o/phonemes.bin", std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

int clocks_until_request(Sc01a& voice) {
  int clocks = 0;
  while (!voice.request() && clocks < kClockHz) {
    voice.run(1);
    ++clocks;
  }
  return clocks;
}
int loudest(Sc01a& voice, int clocks) {
  int most = 0;
  for (int at = 0; at < clocks; at += Sc01a::kSampleClocks) {
    voice.run(Sc01a::kSampleClocks);
    most = std::max({most, voice.sample(), -voice.sample()});
  }
  return most;
}

} // namespace

TEST_CASE("SC-01-A: a phoneme lasts for sixteen ticks of its own length", "[sc01a]") {
  Sc01a voice(our_phonemes(), kClockHz);
  CHECK(voice.request());
  voice.write(0); // its length is 16
  CHECK_FALSE(voice.request());
  CHECK(clocks_until_request(voice) == 72 + 16 * (16 * 4 + 1) * 36 + 2);
}

TEST_CASE("SC-01-A: a new strobe before the end begins again", "[sc01a]") {
  Sc01a voice(our_phonemes(), kClockHz);
  voice.write(0);
  voice.run(10'000);
  voice.write(kSilence); // of length 8
  CHECK(clocks_until_request(voice) == 72 + 16 * (8 * 4 + 1) * 36 + 2);
}

TEST_CASE("SC-01-A: buzzes and hisses sound, silence comes back", "[sc01a]") {
  Sc01a voice(our_phonemes(), kClockHz);
  CHECK(loudest(voice, 20'000) == 0);
  for (const std::uint8_t phoneme : {std::uint8_t{8}, std::uint8_t{1}}) {
    INFO(static_cast<int>(phoneme));
    voice.write(phoneme);
    const int most = loudest(voice, 35'000);
    CHECK(most > 200);
    CHECK(most < 60'000);
    voice.write(kSilence);
    loudest(voice, 100'000);
    CHECK(loudest(voice, 5'000) < 50);
  }
}
