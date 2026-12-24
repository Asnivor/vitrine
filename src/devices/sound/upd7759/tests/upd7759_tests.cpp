// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/upd7759/upd7759.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace {
using vitrine::devices::StereoSynth;
using vitrine::devices::Upd7759;

constexpr int kClock = 5'000'000;
constexpr int kFrame = kClock / 100;

struct Bench {
  Upd7759 chip;
  StereoSynth synth;
  std::vector<std::uint8_t> rom;
  int loudest = 0;

  explicit Bench(std::vector<std::uint8_t> image = {}) : rom(std::move(image)) {
    chip.set_clock(kClock);
    chip.set_rom(rom);
    synth.set_rates(kClock, 48000);
    chip.reset();
  }
  void run() {
    chip.end_frame(kFrame, synth);
    for (const std::int16_t sample : synth.end_frame(kFrame)) {
      loudest = std::max(loudest, sample < 0 ? -sample : sample);
    }
  }
  // Frames until it is quiet, or 1000.
  int frames_spoken() {
    int frames = 0;
    while (chip.busy() && frames < 1000) {
      run();
      ++frames;
    }
    return frames;
  }
};

// Two messages. The first is 512 nibbles at 8 kHz (a divisor of 20), the second silence.
std::vector<std::uint8_t> two_messages() {
  constexpr std::size_t kFirst = 0x10;
  constexpr std::size_t kSecond = 0x200;
  std::vector<std::uint8_t> rom(0x400, 0);
  rom[0] = 1; // the last one's number
  rom[5] = 0;
  rom[6] = static_cast<std::uint8_t>(kFirst / 2);
  rom[7] = 0x01;
  rom[8] = 0x00;
  std::size_t at = kFirst + 1; // the byte at the address itself is passed over
  for (int block = 0; block < 2; ++block) {
    rom[at++] = 0x40 | 19;
    for (int pair = 0; pair < 128; ++pair) {
      rom[at++] = static_cast<std::uint8_t>(pair % 16 < 8 ? 0x77 : 0xFF);
    }
  }
  rom[at] = 0;
  rom[kSecond + 1] = 0x3F; // 65,536 clocks
  return rom;
}

TEST_CASE("The uPD7759 plays a message of its ROM for as long as it lasts", "[upd7759][segaai]") {
  Bench bench(two_messages());
  CHECK_FALSE(bench.chip.busy());
  bench.chip.write(0);
  CHECK(bench.chip.busy());
  const int frames = bench.frames_spoken();
  // 512 samples at 8 kHz are 64 ms, and it takes a little to begin.
  CHECK(frames == 7);
  CHECK(bench.loudest > 1000);
  CHECK_FALSE(bench.chip.take_request()); // it asks nobody
}

TEST_CASE("A uPD7759 message can be silence, and one that isn't there ends at once", "[upd7759][segaai]") {
  Bench bench(two_messages());
  bench.chip.write(1);
  CHECK(bench.frames_spoken() == 11); // 102 ms
  CHECK(bench.loudest == 0);
  bench.chip.write(2);
  CHECK(bench.frames_spoken() == 1);
}

TEST_CASE("A uPD7759 slave asks for each byte", "[upd7759][segaai]") {
  Bench bench;
  std::vector<std::uint8_t> message{0xFF, 0, 0, 0, 0, 0x80 | 19, 63};
  message.insert(message.end(), 32, 0x77);
  message.push_back(0);
  bench.chip.set_slave(true);
  std::size_t sent = 0;
  int time = 0;
  bool over = false;
  while (!over && time < kFrame) {
    time += 10;
    bench.chip.run_to(time, bench.synth);
    if (bench.chip.take_request()) {
      bench.chip.write(sent < message.size() ? message[sent] : 0);
      ++sent;
    }
    over = !bench.chip.busy();
  }
  INFO("sent " << sent << " in " << time);
  CHECK(over);
  // The one asked for after the last is not used.
  CHECK(sent == message.size() + 1);
  bench.chip.set_slave(false);
  bench.chip.write(0);
  CHECK(bench.chip.busy()); // it stands alone again
}

} // namespace
