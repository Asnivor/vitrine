// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/falcon030/crossbar.h"

#include "cores/atari030/clocks.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdlib>
#include <vector>

namespace vitrine::cores::falcon030 {
namespace {
using atari030::kMasterClock;

struct Bench {
  Crossbar crossbar;
  devices::Dsp56001 dsp;
  std::vector<std::uint8_t> ram = std::vector<std::uint8_t>(256 * 1024);
  std::int64_t now = 0;

  Bench() { crossbar.reset(0); }

  void write(int offset, int value) { crossbar.write(offset, static_cast<std::uint8_t>(value), dsp); }
  void address(int offset, std::uint32_t value) {
    write(offset, static_cast<int>(value >> 16));
    write(offset + 2, static_cast<int>(value >> 8 & 0xff));
    write(offset + 4, static_cast<int>(value & 0xff));
  }
  [[nodiscard]] std::uint32_t counter() const {
    return static_cast<std::uint32_t>(crossbar.read(0x09) << 16 | crossbar.read(0x0b) << 8 | crossbar.read(0x0d));
  }
  void run_to(std::int64_t end) {
    while (now < end) {
      now = std::min(crossbar.next_event(), end);
      crossbar.advance(now, ram, dsp);
    }
  }
  // Until a channel that FF8900 watches stops.
  std::int64_t run_out() {
    const auto start = now;
    while (!crossbar.gpip_line() && now - start < kMasterClock) {
      run_to(crossbar.next_event());
    }
    return now - start;
  }
  // Two tracks of 16-bit samples from 1000 to `end`, at 49.17 kHz.
  void play(std::uint32_t end, int control) {
    write(0x00, 0x01);
    write(0x35, 1);
    write(0x21, 0x40);
    write(0x01, 0);
    address(0x03, 0x1000);
    address(0x0f, end);
    write(0x01, control);
  }
};
} // namespace

TEST_CASE("Falcon crossbar: a buffer plays at the codec's rate and its line goes back up", "[falcon030]") {
  Bench bench;
  CHECK(bench.crossbar.gpip_line());
  bench.play(0x1000 + 4000, 0x01);
  CHECK_FALSE(bench.crossbar.gpip_line());
  CHECK(bench.crossbar.timer_line()); // FF8900 leaves timer A out
  const auto taken = bench.run_out();
  const auto expected = 1000 * 512 * kMasterClock / 25175000;
  CHECK(std::abs(taken - expected) <= 2);
  CHECK((bench.crossbar.read(0x01) & 0x01) == 0);
  CHECK(bench.counter() == 0x1000 + 4000);
}

TEST_CASE("Falcon crossbar: the STE's rates divide the board's clock", "[falcon030]") {
  Bench bench;
  bench.play(0x1000 + 2000, 0);
  bench.write(0x35, 0);
  bench.write(0x21, 0x03); // 8 bits, stereo, 50 kHz
  bench.write(0x01, 0x01);
  CHECK(std::abs(bench.run_out() - 1000 * 640) <= 2);
}

TEST_CASE("Falcon crossbar: a looping buffer begins again and says so", "[falcon030]") {
  Bench bench;
  bench.play(0x1000 + 400, 0x03);
  bench.run_to(211 * 256 * kMasterClock / 25175000); // half a frame past the fifth of the second time
  CHECK_FALSE(bench.crossbar.gpip_line());
  CHECK(bench.counter() == 0x1000 + 20);
  bool gpip = false;
  bool timer = false;
  CHECK(bench.crossbar.take_repeat(gpip, timer));
  CHECK(gpip);
  CHECK_FALSE(timer);
  CHECK_FALSE(bench.crossbar.take_repeat(gpip, timer));
}

TEST_CASE("Falcon crossbar: the DMA records what it plays", "[falcon030]") {
  Bench bench;
  for (std::size_t i = 0; i < 400; ++i) {
    bench.ram[0x1000 + i] = static_cast<std::uint8_t>(i * 7);
  }
  bench.write(0x33, 0x00); // both receivers from the DMA
  bench.play(0x1000 + 400, 0);
  bench.write(0x01, 0x80); // the record channel's addresses
  bench.address(0x03, 0x8000);
  bench.address(0x0f, 0x8000 + 400);
  bench.write(0x01, 0x11);
  bench.run_out();
  CHECK(std::equal(bench.ram.begin() + 0x1000, bench.ram.begin() + 0x1000 + 400, bench.ram.begin() + 0x8000));
}

TEST_CASE("Falcon crossbar: the codec sounds, but not at a rate it hasn't got", "[falcon030]") {
  for (const int divider : {1, 12}) {
    CAPTURE(divider);
    Bench bench;
    for (std::size_t i = 0; i < 16000; i += 4) {
      const int level = (i / 4 / 50 & 1) != 0 ? 8000 : -8000; // 490 Hz
      for (std::size_t side = 0; side < 4; side += 2) {
        bench.ram[0x1000 + i + side] = static_cast<std::uint8_t>(level >> 8);
        bench.ram[0x1000 + i + side + 1] = static_cast<std::uint8_t>(level);
      }
    }
    bench.play(0x1000 + 16000, 0x03);
    bench.write(0x35, divider);
    const auto frame = kMasterClock / 50 / 4 * 4;
    bench.run_to(frame);
    const std::vector<std::int16_t> silence(4096);
    const auto sound = bench.crossbar.finish(frame, silence).samples;
    CHECK(sound.size() / 2 >= 959);
    CHECK(sound.size() / 2 <= 961);
    const int peak = *std::ranges::max_element(sound);
    CHECK((peak > 5000) == (divider == 1));
    CHECK((peak == 0) == (divider == 12));
  }
}

} // namespace vitrine::cores::falcon030
