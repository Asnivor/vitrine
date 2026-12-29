// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/ym2610/ym2610.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdlib>
#include <limits>
#include <utility>
#include <vector>

namespace {

constexpr int kClock = 8'000'000;

struct Bench {
  Bench() { synth.set_rates(kClock, 48000); }

  void write(int half, int reg, int value) {
    chip.write(half * 2, static_cast<std::uint8_t>(reg));
    chip.write(half * 2 + 1, static_cast<std::uint8_t>(value));
  }

  // The loudest of each side in so many fiftieths of a second.
  std::pair<int, int> run(int frames) {
    std::pair<int, int> most;
    for (int frame = 0; frame < frames; ++frame) {
      constexpr int kFrame = kClock / 50;
      now += kFrame;
      chip.run_to(now, synth, start);
      const auto samples = synth.end_frame(static_cast<std::uint32_t>(kFrame));
      start = now;
      for (std::size_t at = 0; at + 1 < samples.size(); at += 2) {
        most.first = std::max(most.first, std::abs(static_cast<int>(samples[at])));
        most.second = std::max(most.second, std::abs(static_cast<int>(samples[at + 1])));
      }
    }
    return most;
  }

  vitrine::devices::StereoSynth synth;
  vitrine::devices::Ym2610 chip{1, 1};
  std::int64_t now = 0;
  std::int64_t start = 0;
};

} // namespace

TEST_CASE("YM2610: its timer interrupts to the clock", "[ym2610]") {
  Bench bench;
  bench.write(0, 0x26, 0xC0); // timer B: 64 times 16 samples
  bench.write(0, 0x27, 0x0A);
  constexpr std::int64_t kPeriod = 64 * 16 * 144;
  CHECK(bench.chip.next_event() == kPeriod);
  bench.chip.run_to(kPeriod - 1, bench.synth, 0);
  CHECK_FALSE(bench.chip.interrupt());
  bench.chip.run_to(kPeriod, bench.synth, 0);
  CHECK(bench.chip.interrupt());
  CHECK((bench.chip.read(0) & 0x02) != 0);
  bench.write(0, 0x27, 0x2A);
  CHECK_FALSE(bench.chip.interrupt());
  bench.write(0, 0x27, 0x00);
  CHECK(bench.chip.next_event() == std::numeric_limits<std::int64_t>::max());
}

TEST_CASE("YM2610: tones, and samples on either side", "[ym2610]") {
  std::vector<std::uint8_t> rom(0x1000);
  for (std::size_t at = 0; at < rom.size(); ++at) {
    rom[at] = (at / 4 & 1) != 0 ? 0x77 : 0xFF;
  }
  Bench bench;
  bench.chip.set_samples(rom, rom);
  bench.run(5);

  SECTION("a tone is on both") {
    bench.write(0, 0x00, 0x80);
    bench.write(0, 0x01, 0x00);
    bench.write(0, 0x07, 0x3E);
    bench.write(0, 0x08, 0x0F);
    const auto [left, right] = bench.run(5);
    CHECK(left > 1000);
    CHECK(left == right);
  }
  SECTION("the first of the six channels") {
    bench.write(1, 0x01, 0x3F);
    bench.write(1, 0x08, 0x9F); // the left
    bench.write(1, 0x10, 0x00);
    bench.write(1, 0x18, 0x00);
    bench.write(1, 0x20, 0x0F);
    bench.write(1, 0x28, 0x00);
    bench.write(1, 0x00, 0x01);
    const auto [left, right] = bench.run(5);
    CHECK(left > 500);
    CHECK(right < 50);
  }
  SECTION("the one of any rate") {
    bench.write(0, 0x11, 0x40); // the right
    bench.write(0, 0x12, 0x00);
    bench.write(0, 0x13, 0x00);
    bench.write(0, 0x14, 0x0F);
    bench.write(0, 0x15, 0x00);
    bench.write(0, 0x19, 0x00);
    bench.write(0, 0x1A, 0x40);
    bench.write(0, 0x1B, 0xFF);
    bench.write(0, 0x10, 0x80);
    const auto [left, right] = bench.run(5);
    CHECK(right > 500);
    CHECK(left < 50);
  }
}
