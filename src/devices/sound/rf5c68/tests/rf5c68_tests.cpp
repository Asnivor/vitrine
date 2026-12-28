// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/rf5c68/rf5c68.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <vector>

using vitrine::devices::Rf5c68;

namespace {

constexpr int kClock = 8'000'000;

struct Bench {
  Bench() {
    synth.set_rates(kClock, 48000);
    chip.reset();
  }

  void channel(int number, int from, int loop, int step, int pan) {
    chip.write(7, static_cast<std::uint8_t>(0xC0 | number));
    chip.write(0, 0xFF);
    chip.write(1, static_cast<std::uint8_t>(pan));
    chip.write(2, static_cast<std::uint8_t>(step));
    chip.write(3, static_cast<std::uint8_t>(step >> 8));
    chip.write(4, static_cast<std::uint8_t>(loop));
    chip.write(5, static_cast<std::uint8_t>(loop >> 8));
    chip.write(6, static_cast<std::uint8_t>(from >> 8));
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
  Rf5c68 chip;
  std::int64_t now = 0;
  std::int64_t start = 0;
};

} // namespace

TEST_CASE("RF5C68 plays a looped square wave at its pitch, on the side it is panned to", "[fmtowns][rf5c68]") {
  Bench bench;
  auto memory = bench.chip.memory();
  CHECK(memory[0x1234] == 0xFF);
  // 64 bytes a cycle, then the stop code that sends it back.
  for (std::size_t i = 0; i < 64; ++i) {
    memory[0x2000 + i] = i < 32 ? 0xE0 : 0x60;
  }
  bench.channel(2, 0x2000, 0x2000, 0x0800, 0x0F);
  bench.chip.write(8, static_cast<std::uint8_t>(~0x04));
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
  // 8 MHz / 384 / 64 = 325.5 Hz. The stop code itself takes no sample's time.
  CHECK(crossings >= 325);
  CHECK(crossings <= 326);
  CHECK(left > 10000);
  CHECK(right == 0);
}

TEST_CASE("RF5C68 flags the banks a channel leaves, and stops at a stop code", "[fmtowns][rf5c68]") {
  Bench bench;
  auto memory = bench.chip.memory();
  std::fill(memory.begin() + 0x3F00, memory.begin() + 0x4010, std::uint8_t{0x80});
  bench.channel(0, 0x3F00, 0x8000, 0x0800, 0xFF);
  bench.chip.write(8, 0xFE);
  bench.chip.run_to(384 * 255, bench.synth, 0);
  CHECK(bench.chip.banks_left() == 0);
  bench.chip.run_to(384 * 256, bench.synth, 0);
  CHECK(bench.chip.take_banks_left() == 0x02); // bank 3
  CHECK(bench.chip.banks_left() == 0);

  std::vector<std::byte> bytes;
  auto writer = vitrine::emu::StateArchive::writer(bytes);
  bench.chip.sync_state(writer);
  Rf5c68 copy;
  auto reader = vitrine::emu::StateArchive::reader(bytes);
  copy.sync_state(reader);
  CHECK(copy.next_event() == bench.chip.next_event());
  copy.run_to(384 * 400, bench.synth, 0);
  CHECK(copy.banks_left() == 0);
}

TEST_CASE("RF5C68's window follows its bank", "[fmtowns][rf5c68]") {
  Bench bench;
  bench.chip.write(7, 0x05);
  bench.chip.write_memory(0x123, 0x77);
  CHECK(bench.chip.memory()[0x5123] == 0x77);
  bench.chip.write(7, 0x43); // a channel, which leaves the bank
  CHECK(bench.chip.read_memory(0x123) == 0x77);
}

TEST_CASE("RF5C164 tells where its channels are, and rewinds them while it is off", "[megadrive][rf5c68]") {
  Rf5c68 chip(Rf5c68::Part::Rf5c164);
  std::ranges::fill(chip.memory(), std::uint8_t{0x10});
  chip.write(7, 0xC2); // on, the third channel
  chip.write(6, 0x12); // its start
  chip.write(3, 0x08); // a byte for each sample
  chip.write(8, 0xFB);
  CHECK(chip.read_address(5) == 0x12);
  CHECK(chip.read_address(4) == 0x00);
  vitrine::devices::StereoSynth synth;
  synth.set_rates(12'500'000, 44'100);
  chip.run_to(std::int64_t{Rf5c68::kClocksPerSample} * 5, synth, 0);
  CHECK(chip.read_address(4) == 0x05);
  chip.write(7, 0x00);
  CHECK(chip.read_address(4) == 0x00);
}
