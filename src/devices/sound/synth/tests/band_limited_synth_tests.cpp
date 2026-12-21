// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/synth/band_limited_synth.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

using vitrine::devices::BandLimitedSynth;

namespace {

// Read the complete frame and append its samples to out.
void read_frame(BandLimitedSynth& synth, std::uint32_t frame_length, std::vector<std::int16_t>& out) {
  synth.end_frame(frame_length);
  const int count = synth.samples_available();
  const std::size_t first = out.size();
  out.resize(first + static_cast<std::size_t>(count));
  synth.read_samples(out.data() + first, count, 1);
}

std::vector<std::int16_t> read_frame(BandLimitedSynth& synth, std::uint32_t frame_length) {
  std::vector<std::int16_t> out;
  read_frame(synth, frame_length, out);
  return out;
}

} // namespace

TEST_CASE("BandLimitedSynth: no deltas produce only zero samples", "[blsynth]") {
  BandLimitedSynth synth{2048};
  synth.set_rates(1'000'000, 48000);

  std::vector<std::int16_t> samples;
  for (int frame = 0; frame < 20; ++frame) {
    read_frame(synth, 1000, samples);
  }

  REQUIRE_FALSE(samples.empty());
  for (const std::int16_t sample : samples) {
    CHECK(sample == 0);
  }
}

TEST_CASE("BandLimitedSynth: one step settles to the delta level", "[blsynth]") {
  constexpr int kAmplitude = 1000;
  BandLimitedSynth synth{2048};
  synth.set_rates(1000, 100);

  synth.add_delta(500, kAmplitude);
  const std::vector<std::int16_t> samples = read_frame(synth, 1000);
  REQUIRE(static_cast<int>(samples.size()) == 100);

  // Before the step's output position, every sample is zero.
  for (int index = 0; index < 50; ++index) {
    CHECK(samples[static_cast<std::size_t>(index)] == 0);
  }

  // Each kernel phase sums to one, so an integer delta A maps to the steady level A.
  for (int index = 96; index < 100; ++index) {
    CHECK(std::abs(static_cast<int>(samples[static_cast<std::size_t>(index)]) - kAmplitude) <= 2);
  }
}

TEST_CASE("BandLimitedSynth: equal opposite steps leave no DC drift", "[blsynth]") {
  constexpr int kAmplitude = 1000;
  BandLimitedSynth synth{2048};
  synth.set_rates(1'000'000, 48000);
  synth.add_delta(0, kAmplitude);

  std::vector<std::int16_t> samples;
  for (int frame = 0; frame < 100; ++frame) {
    if (frame == 50) {
      synth.add_delta(500, -kAmplitude);
    }
    read_frame(synth, 1000, samples);
  }

  REQUIRE(samples.size() >= 20);
  for (std::size_t index = samples.size() - 20; index < samples.size(); ++index) {
    CHECK(std::abs(static_cast<int>(samples[index])) <= 2);
  }
}

TEST_CASE("BandLimitedSynth: sample counts follow clock and sample rates", "[blsynth]") {
  const std::pair<double, double> rates[] = {
      {3'546'900.0, 44100.0},
      {3'546'900.0, 48000.0},
      {1'000'000.0, 44100.0},
      {1'000'000.0, 48000.0},
  };

  for (const auto [clock_rate, sample_rate] : rates) {
    constexpr int kFrameLength = 10000;
    BandLimitedSynth synth{10000};
    synth.set_rates(clock_rate, sample_rate);
    std::uint64_t total = 0;

    for (int frame = 0; frame < 100; ++frame) {
      synth.end_frame(kFrameLength);
      const int count = synth.samples_available();
      std::vector<std::int16_t> samples(static_cast<std::size_t>(count));
      synth.read_samples(samples.data(), count, 1);
      total += static_cast<std::uint64_t>(count);

      const double expected_frame = kFrameLength * sample_rate / clock_rate;
      CHECK(std::abs(static_cast<double>(count) - expected_frame) <= 1.0);
    }

    const double exact_total = 100.0 * kFrameLength * sample_rate / clock_rate;
    CHECK(std::abs(static_cast<double>(total) - exact_total) <= 1.0);
  }
}

TEST_CASE("BandLimitedSynth: frame boundaries are seamless", "[blsynth]") {
  constexpr int kAmplitude = 1000;

  BandLimitedSynth split{2048};
  split.set_rates(1000, 100);
  split.add_delta(999, kAmplitude);
  std::vector<std::int16_t> split_samples;
  read_frame(split, 1000, split_samples);
  split.add_delta(1, kAmplitude);
  read_frame(split, 1000, split_samples);

  BandLimitedSynth long_frame{2048};
  long_frame.set_rates(1000, 100);
  long_frame.add_delta(999, kAmplitude);
  long_frame.add_delta(1001, kAmplitude);
  const std::vector<std::int16_t> long_samples = read_frame(long_frame, 2000);

  REQUIRE(split_samples.size() == long_samples.size());
  CHECK(split_samples == long_samples);
}

TEST_CASE("BandLimitedSynth: identical steps are deterministic", "[blsynth]") {
  BandLimitedSynth first{2048};
  BandLimitedSynth second{2048};
  first.set_rates(1'773'400, 48000);
  second.set_rates(1'773'400, 48000);

  std::vector<std::int16_t> first_samples;
  std::vector<std::int16_t> second_samples;
  for (int frame = 0; frame < 20; ++frame) {
    for (std::uint32_t time = 0; time < 69888; time += 997) {
      const int delta = (time / 997) % 2 == 0 ? 400 : -400;
      first.add_delta(time, delta);
      second.add_delta(time, delta);
    }
    read_frame(first, 69888, first_samples);
    read_frame(second, 69888, second_samples);
  }

  CHECK(first_samples == second_samples);
}
