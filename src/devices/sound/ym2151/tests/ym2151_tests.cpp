// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/ym2151/ym2151.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <limits>
#include <vector>

namespace {

constexpr int kClock = 4'000'000;

struct Bench {
  Bench() { synth.set_rates(kClock, 48000); }

  void write(int reg, int value) {
    chip.write_address(static_cast<std::uint8_t>(reg));
    chip.write_data(static_cast<std::uint8_t>(value));
  }

  // The algorithm-7 voice on channel 0 at A4 (octave 4, note code 0Ah at a 3.58 MHz clock).
  void key_on() {
    write(0x20, 0xC7);
    write(0x28, 0x4A);
    for (int slot = 0; slot < 32; slot += 8) {
      write(0x40 + slot, 1);
      write(0x60 + slot, slot == 0 ? 0 : 127);
      write(0x80 + slot, 31);
      write(0xE0 + slot, 15);
    }
    write(0x08, 0x08);
  }

  // The synth holds a frame at a time, so the run goes in fiftieths of a second.
  std::vector<std::int16_t> run(int frames) {
    std::vector<std::int16_t> result;
    for (int frame = 0; frame < frames; ++frame) {
      constexpr int kFrame = kClock / 50;
      now += kFrame;
      chip.run_to(now, synth, start);
      const auto samples = synth.end_frame(static_cast<std::uint32_t>(kFrame));
      start = now;
      result.insert(result.end(), samples.begin(), samples.end());
    }
    return result;
  }

  vitrine::devices::StereoSynth synth;
  vitrine::devices::Ym2151 chip;
  std::int64_t now = 0;
  std::int64_t start = 0;
};

} // namespace

TEST_CASE("YM2151 timer A interrupts to the clock and restores", "[x68000][ym2151]") {
  Bench bench;
  bench.write(0x10, 0xFF);
  bench.write(0x11, 0x03);
  bench.write(0x14, 0x05);
  // BUSY hasn't risen yet at the clock of the write.
  CHECK_FALSE((bench.chip.status() & 0x80) != 0);
  // Timer A: 64 x (1024 - 1023) clocks.
  const std::int64_t expiry = bench.chip.next_event();
  REQUIRE(expiry == 64);
  bench.chip.run_to(expiry - 1, bench.synth, 0);
  CHECK_FALSE(bench.chip.interrupt());

  std::vector<std::byte> bytes;
  auto writer = vitrine::emu::StateArchive::writer(bytes);
  bench.chip.sync_state(writer);
  bench.chip.run_to(expiry, bench.synth, 0);
  CHECK(bench.chip.interrupt());
  CHECK((bench.chip.status() & 0x01) != 0);
  bench.write(0x14, 0x10);
  CHECK_FALSE(bench.chip.interrupt());

  auto reader = vitrine::emu::StateArchive::reader(bytes);
  bench.chip.sync_state(reader);
  CHECK_FALSE(bench.chip.interrupt());
  bench.chip.run_to(expiry, bench.synth, 0);
  CHECK(bench.chip.interrupt());
}

TEST_CASE("YM2151 drives CT1 and CT2 from register 1B", "[x68000][ym2151]") {
  Bench bench;
  CHECK(bench.chip.outputs() == 0);
  bench.write(0x1B, 0x80);
  CHECK(bench.chip.outputs() == 2);
  bench.write(0x1B, 0x40);
  CHECK(bench.chip.outputs() == 1);
  CHECK(bench.chip.next_event() == std::numeric_limits<std::int64_t>::max());
}

TEST_CASE("YM2151 plays a note at the chip clock's pitch", "[x68000][ym2151]") {
  Bench bench;
  bench.key_on();
  bench.run(5);
  const auto samples = bench.run(12);
  REQUIRE(samples.size() == 23040);
  int crossings = 0;
  int peak = 0;
  for (std::size_t i = 2; i < samples.size(); i += 2) {
    crossings += samples[i - 2] < 0 && samples[i] >= 0 ? 1 : 0;
    peak = std::max(peak, std::abs(static_cast<int>(samples[i])));
  }
  // 440 Hz at 3.579545 MHz is 491.7 Hz at 4 MHz: 118 cycles in 0.24 seconds.
  CHECK(crossings >= 117);
  CHECK(crossings <= 119);
  CHECK(peak > 7000);
  CHECK(peak < 9000);
}

TEST_CASE("YM2151 shows BUSY a moment after a data write, until 64 clocks have gone", "[x68000][ym2151]") {
  Bench bench;
  const auto busy_at = [&](std::int64_t clock) {
    bench.chip.run_to(clock, bench.synth, 0);
    return (bench.chip.status() & 0x80) != 0;
  };
  bench.write(0x20, 0xC7);
  CHECK_FALSE(busy_at(4));
  CHECK(busy_at(8));
  CHECK(busy_at(63));
  CHECK_FALSE(busy_at(64));
}
