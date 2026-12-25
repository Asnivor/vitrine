// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/mea8000/mea8000.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <vector>

namespace {

using vitrine::devices::Mea8000;

constexpr std::uint8_t kReady = 0x80;
constexpr int kFrameSamples = 512; // 8 ms at 64 kHz

void send(Mea8000& chip, std::initializer_list<int> values) {
  for (const int value : values) {
    chip.write_data(static_cast<std::uint8_t>(value));
  }
}
std::vector<int> run(Mea8000& chip, int samples) {
  std::vector<int> out;
  for (int index = 0; index < samples; ++index) {
    out.push_back(chip.sample());
  }
  return out;
}
int loudest(const std::vector<int>& samples) {
  int peak = 0;
  for (const int value : samples) {
    peak = std::max(peak, std::abs(value));
  }
  return peak;
}

} // namespace

TEST_CASE("MEA 8000 takes a pitch, a frame and one more", "[mea8000]") {
  Mea8000 chip;
  CHECK(chip.status() == kReady);
  CHECK(loudest(run(chip, 100)) == 0);
  send(chip, {60});
  CHECK(chip.status() == kReady);
  send(chip, {0xFF, 0x90, 0x87, 0x80}); // loudness 15, 8 ms
  CHECK(chip.status() == kReady);
  send(chip, {0xFF, 0x90, 0x87, 0x80});
  CHECK(chip.status() == 0);
  // the first frame's end makes room
  (void)run(chip, kFrameSamples);
  CHECK(chip.status() == kReady);
}

TEST_CASE("MEA 8000 speaks, fades and stops", "[mea8000]") {
  for (const int step : {0, 16}) { // a voice, then noise
    Mea8000 chip;
    send(chip, {60, 0xFF, 0x90, 0x87, 0x80 | step, 0xFF, 0x90, 0x87, 0x80 | step});
    (void)run(chip, kFrameSamples);
    CHECK(loudest(run(chip, kFrameSamples)) > 1000);
    CHECK(chip.status() == 0); // it takes nothing while it fades
    (void)run(chip, kFrameSamples); // the fading frame
    CHECK(loudest(run(chip, kFrameSamples)) == 0);
    CHECK(chip.status() == kReady);
  }
}

TEST_CASE("MEA 8000 repeats the last frame until it is told to stop", "[mea8000]") {
  Mea8000 chip;
  chip.write_command(0x0C);
  send(chip, {60, 0xFF, 0x90, 0x87, 0x80, 0xFF, 0x90, 0x87, 0x80});
  (void)run(chip, 10 * kFrameSamples);
  CHECK(loudest(run(chip, kFrameSamples)) > 1000);
  chip.write_command(0x10);
  CHECK(loudest(run(chip, kFrameSamples)) == 0);
}

TEST_CASE("MEA 8000 frames last 8 to 64 ms", "[mea8000]") {
  for (int duration = 0; duration < 4; ++duration) {
    Mea8000 chip;
    const int last = 0x80 | (duration << 5);
    send(chip, {60, 0xFF, 0x90, 0x87, last, 0xFF, 0x90, 0x87, last});
    (void)run(chip, (kFrameSamples << duration) - 1);
    CHECK(chip.status() == 0);
    (void)chip.sample();
    CHECK(chip.status() == kReady);
  }
}
