// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/huc6230/huc6230.h"
#include "devices/sound/synth/band_limited_synth.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>

using namespace vitrine::devices;

namespace {

constexpr int kFrame = 359'000;

struct Bench {
  StereoSynth synth;
  HuC6230 chip;
  int time = 0;

  Bench() {
    synth.set_rates(21'477'272, 48'000);
    chip.reset(0, synth);
  }
  void set(int address, int value) { chip.write(address, static_cast<std::uint8_t>(value), time, synth); }
  void step(int first, int second, int rate = 0) {
    time += 682;
    chip.step({first, second}, rate, time, synth);
  }
  // The loudest of the left and of the right side up to now.
  std::array<int, 2> loudest() {
    chip.end_frame(kFrame, synth);
    const auto samples = synth.end_frame(kFrame);
    std::array<int, 2> most{};
    for (std::size_t at = 0; at < samples.size(); ++at) {
      most[at % 2] = std::max(most[at % 2], std::abs(int{samples[at]}));
    }
    time = 0;
    return most;
  }
};

} // namespace

TEST_CASE("HuC6230: a voice of ADPCM on the side where it is loud", "[huc6230][pcfx]") {
  Bench bench;
  bench.set(0x11, 0x3F); // the first voice left, the second nowhere
  for (int at = 0; at < 200; ++at) {
    bench.step(7, 7);
  }
  const auto loud = bench.loudest();
  CHECK(loud[0] > 5000);
  CHECK(loud[1] == 0);
}

TEST_CASE("HuC6230: four steps less of volume are half the level", "[huc6230][pcfx]") {
  std::array<int, 2> levels{};
  for (std::size_t round = 0; round < levels.size(); ++round) {
    Bench bench;
    bench.set(0x11, round == 0 ? 0x3F : 0x3B); // four times 1.5 dB
    for (int at = 0; at < 100; ++at) {
      bench.step(7, -1);
    }
    levels[round] = bench.loudest()[0];
  }
  CHECK(std::abs(levels[0] - 2 * levels[1]) < 100);
}

TEST_CASE("HuC6230: a voice that is held says nothing, and begins from nothing", "[huc6230][pcfx]") {
  Bench bench;
  bench.set(0x11, 0x3F);
  bench.set(0x10, 0x10);
  for (int at = 0; at < 50; ++at) {
    bench.step(7, -1);
  }
  CHECK(bench.loudest()[0] == 0);
}

TEST_CASE("HuC6230: the disc's sound comes up slowly", "[huc6230][pcfx]") {
  Bench bench;
  const auto play = [&bench](int samples) {
    for (int at = 0; at < samples; ++at) {
      bench.time += 487;
      bench.chip.line_in(20'000, 20'000, 487, std::min(bench.time, kFrame - 1), bench.synth);
    }
  };
  play(100);
  CHECK(bench.loudest()[0] == 0); // no volume yet
  bench.set(0x15, 0x3F);
  play(700);
  const auto soon = bench.loudest();
  for (int frame = 0; frame < 120; ++frame) {
    play(700);
    (void)bench.loudest();
  }
  bench.chip.line_in(-20'000, 0, 487, 0, bench.synth);
  const auto later = bench.loudest();
  CHECK(later[0] > soon[0]);
  CHECK(later[1] == 0);
}
