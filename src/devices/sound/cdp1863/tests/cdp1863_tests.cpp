// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/cdp1863/cdp1863.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace {

using vitrine::devices::Cdp1863;
using vitrine::devices::StereoSynth;

constexpr int kMachineHz = 1'760'640;
constexpr int kFrameClocks = 29'344;
constexpr int kFrames = 60;

// The rising edges in a second of sound.
int count_waves(Cdp1863& chip) {
  StereoSynth synth;
  synth.set_rates(kMachineHz, 48000.0);
  int waves = 0;
  bool high = false;
  for (int frame = 0; frame < kFrames; ++frame) {
    chip.end_frame(synth, kFrameClocks);
    const auto samples = synth.end_frame(kFrameClocks);
    for (std::size_t index = 0; index < samples.size(); index += 2) {
      constexpr int kThreshold = 2000;
      if (!high && samples[index] > kThreshold) {
        high = true;
        ++waves;
      } else if (high && samples[index] < -kThreshold) {
        high = false;
      }
    }
  }
  return waves;
}

} // namespace

TEST_CASE("CDP1863 divides its clock", "[cdp1863]") {
  Cdp1863 chip("test", kMachineHz);
  chip.set_amplitude(8000);
  chip.set_latch(63);
  chip.set_clock(440'560, 8);
  chip.set_output_enabled(true);
  // 440560 / 8 / 64 / 2
  CHECK(std::abs(count_waves(chip) - 430) <= 2);
  chip.set_latch(31);
  CHECK(std::abs(count_waves(chip) - 860) <= 3);
  chip.set_output_enabled(false);
  count_waves(chip);
  CHECK(count_waves(chip) == 0);
}

TEST_CASE("CDP1863 without a clock is silent", "[cdp1863]") {
  Cdp1863 chip("test", kMachineHz);
  chip.set_amplitude(8000);
  chip.set_output_enabled(true);
  CHECK(count_waves(chip) <= 1);
}

TEST_CASE("CDP1863 states round-trip", "[cdp1863]") {
  Cdp1863 first("test", kMachineHz);
  first.set_amplitude(8000);
  first.set_latch(100);
  first.set_clock(440'560, 8);
  first.set_output_enabled(true);
  count_waves(first);
  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  first.sync_state(writer);
  Cdp1863 second("test", kMachineHz);
  auto reader = vitrine::emu::StateArchive::reader(saved);
  second.sync_state(reader);
  reader.finish();
  CHECK(count_waves(first) == count_waves(second));
}
