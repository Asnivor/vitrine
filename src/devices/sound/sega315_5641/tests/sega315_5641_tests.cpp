// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/sega315_5641/sega315_5641.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdlib>

using namespace vitrine;

namespace {

constexpr int kClock = 1'280'000;
constexpr int kFrame = kClock / 200;

struct Bench {
  Bench() {
    synth.set_rates(kClock, 48000);
    voice.set_clock(kClock);
    voice.reset();
  }
  // The loudest sample.
  int run(int frames) {
    int most = 0;
    for (int frame = 0; frame < frames; ++frame) {
      voice.end_frame(kFrame, synth);
      for (const std::int16_t sample : synth.end_frame(static_cast<std::uint32_t>(kFrame))) {
        most = std::max(most, std::abs(int{sample}));
      }
    }
    return most;
  }

  devices::StereoSynth synth;
  devices::Sega315_5641 voice;
};

} // namespace

TEST_CASE("Sega 315-5641: the queue's space", "[sega315_5641]") {
  Bench bench;
  CHECK(bench.voice.space() == 63);
  for (int count = 0; count < 20; ++count) {
    bench.voice.write_data(0);
  }
  CHECK(bench.voice.space() == 43);
  bench.voice.write_control(0x80);
  CHECK(bench.voice.space() == 63);
}

TEST_CASE("Sega 315-5641: a message is taken from the queue, and the last byte asks for more", "[sega315_5641]") {
  Bench bench;
  bench.voice.write_control(0x80);
  bench.voice.write_control(0x08);
  CHECK_FALSE(bench.voice.busy());
  bench.voice.write_control(0x48);
  bench.voice.write_data(0);    // not used
  bench.voice.write_data(0x9F); // a block at 5 kHz
  bench.voice.write_data(63);   // of 64 nibbles
  for (int count = 0; count < 32; ++count) {
    bench.voice.write_data(count % 8 < 4 ? 0x77 : 0xFF);
  }
  bench.voice.write_data(0); // the end
  CHECK_FALSE(bench.voice.take_empty());
  CHECK(bench.run(1) > 500);
  CHECK(bench.voice.busy());
  bench.run(4);
  CHECK_FALSE(bench.voice.busy());
  CHECK(bench.voice.take_empty());
  CHECK(bench.voice.space() == 63);
}
