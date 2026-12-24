// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/pssj/pssj_dac.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdlib>
#include <span>

namespace vitrine::devices {
namespace {

constexpr double kClock = 3'579'545;

struct Bench {
  Bench() { synth.set_rates(kClock, 48000); }
  void run(std::int64_t clocks) {
    time += clocks;
    dac.run_to(time, synth, 0);
  }

  StereoSynth synth{8192};
  PssjDac dac;
  std::int64_t time = 0;
};

} // namespace

TEST_CASE("The PSSJ asks for a byte once in each period of its divider", "[pssj]") {
  Bench bench;
  bench.dac.write(2, 0x90);
  bench.dac.write(3, 0xE1); // 400 clocks, at full volume
  bench.dac.write(0, 0x17);
  bench.dac.write(0, 0x1F); // as the BIOS starts it
  int bytes = 0;
  for (int clocks = 0; clocks < 40000; clocks += 10) {
    if (bench.dac.data_request()) {
      ++bytes;
      bench.dac.dma_write(static_cast<std::uint8_t>(bytes));
    }
    CHECK_FALSE(bench.dac.data_request());
    bench.run(10);
  }
  CHECK(bytes == 100);
  CHECK(bench.dac.read(1) == 100);
}

TEST_CASE("The PSSJ interrupts at the end of a block until its clear bit is low", "[pssj]") {
  Bench bench;
  bench.dac.write(0, 0x1F);
  CHECK((bench.dac.read(0) & 0x08) == 0);
  bench.dac.terminal_count();
  CHECK(bench.dac.interrupt());
  CHECK((bench.dac.read(0) & 0x08) != 0);
  bench.dac.write(0, 0x0F); // no interrupt, but the flag stays
  CHECK_FALSE(bench.dac.interrupt());
  CHECK((bench.dac.read(0) & 0x08) != 0);
  bench.dac.write(0, 0x07);
  bench.dac.write(0, 0x1F);
  CHECK_FALSE(bench.dac.interrupt());
}

TEST_CASE("The PSSJ's sound channel plays its three waves at its volume", "[pssj]") {
  const auto loudest = [](int wave, int volume) {
    Bench bench;
    bench.dac.write(0, 1);
    bench.dac.write(1, static_cast<std::uint8_t>(wave));
    bench.dac.write(2, 100); // 1.1 kHz
    bench.dac.write(3, static_cast<std::uint8_t>(volume << 5));
    bench.run(100'000);
    int most = 0;
    for (const std::int16_t sample : bench.synth.end_frame(100'000)) {
      most = std::max(most, std::abs(static_cast<int>(sample)));
    }
    return most;
  };
  CHECK(loudest(0x07, 7) > 2000);
  CHECK(loudest(0x40, 7) > 2000);
  CHECK(loudest(0x80, 7) > 2000);
  CHECK(loudest(0x07, 0) == 0);
  const int full = loudest(0x07, 7);
  const int half = loudest(0x07, 5);
  CHECK(half > full * 45 / 100);
  CHECK(half < full * 55 / 100);
}

} // namespace vitrine::devices
