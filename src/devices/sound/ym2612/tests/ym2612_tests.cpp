// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/ym2612/ym2612.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <vector>

namespace {

constexpr int kClock = 8'000'000;

struct Bench {
  Bench() { synth.set_rates(kClock, 48000); }

  void write(int bank, int reg, int value) {
    chip.write_address(bank, static_cast<std::uint8_t>(reg));
    chip.write_data(bank, static_cast<std::uint8_t>(value));
  }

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
  vitrine::devices::Ym2612 chip{vitrine::devices::Ym2612::Part::kYm3438};
  std::int64_t now = 0;
  std::int64_t start = 0;
};

} // namespace

TEST_CASE("YM3438 plays a note of its second bank at the chip clock's pitch", "[fmtowns][ym2612]") {
  Bench bench;
  // Channel 4, algorithm 7, one operator at full level.
  for (int slot = 0; slot < 16; slot += 4) {
    bench.write(1, 0x30 + slot, 0x01);
    bench.write(1, 0x40 + slot, slot == 0 ? 0 : 127);
    bench.write(1, 0x50 + slot, 31);
    bench.write(1, 0x60 + slot, 0);
    bench.write(1, 0x70 + slot, 0);
    bench.write(1, 0x80 + slot, 15);
  }
  bench.write(1, 0xB0, 0x07);
  bench.write(1, 0xB4, 0x80); // the left only
  bench.write(1, 0xA4, 0x22); // block 4, F-number 654h
  bench.write(1, 0xA0, 0x8D);
  bench.write(0, 0x28, 0xF4);
  bench.run(5);
  const auto samples = bench.run(50);
  int crossings = 0;
  int left = 0;
  int right = 0;
  for (std::size_t i = 2; i < samples.size(); i += 2) {
    crossings += samples[i - 2] < 0 && samples[i] >= 0 ? 1 : 0;
    left = std::max(left, std::abs(static_cast<int>(samples[i])));
    right = std::max(right, std::abs(static_cast<int>(samples[i + 1])));
  }
  // F-number 653 in block 4: 653 x 2^3 / 2^20 of the 55,556 Hz rate, 276.8 Hz.
  CHECK(crossings >= 276);
  CHECK(crossings <= 278);
  CHECK(left > 2000);
  CHECK(right < left / 20);
}

TEST_CASE("YM2612 timer A interrupts to the clock and restores", "[fmtowns][ym2612]") {
  Bench bench;
  bench.write(0, 0x24, 0xFF);
  bench.write(0, 0x25, 0x03);
  bench.write(0, 0x27, 0x05);
  const std::int64_t expiry = bench.chip.next_event();
  REQUIRE(expiry == 144);
  bench.chip.run_to(expiry - 1, bench.synth, 0);
  CHECK_FALSE(bench.chip.interrupt());
  std::vector<std::byte> bytes;
  auto writer = vitrine::emu::StateArchive::writer(bytes);
  bench.chip.sync_state(writer);
  bench.chip.run_to(expiry, bench.synth, 0);
  CHECK(bench.chip.interrupt());
  CHECK((bench.chip.status() & 1) != 0);
  bench.write(0, 0x27, 0x15);
  CHECK_FALSE(bench.chip.interrupt());
  auto reader = vitrine::emu::StateArchive::reader(bytes);
  bench.chip.sync_state(reader);
  bench.chip.run_to(expiry, bench.synth, 0);
  CHECK(bench.chip.interrupt());
}
