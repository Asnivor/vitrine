// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/reverb/freeverb.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>
#include <span>
#include <vector>

namespace {

using vitrine::devices::Freeverb;

double mean_square(std::span<const std::int16_t> stereo, std::size_t first_frame, std::size_t last_frame) {
  double sum = 0.0;
  std::size_t count = 0;
  for (std::size_t frame = first_frame; frame < last_frame; ++frame) {
    const std::size_t i = frame * 2;
    if (i + 1 >= stereo.size()) {
      break;
    }
    for (std::size_t channel = 0; channel < 2; ++channel) {
      const double sample = static_cast<double>(stereo[i + channel]);
      sum += sample * sample;
      ++count;
    }
  }
  return count == 0 ? 0.0 : sum / static_cast<double>(count);
}

std::vector<std::int16_t> impulse_tail(int room, int wet, int frames) {
  std::vector<std::int16_t> audio(static_cast<std::size_t>(frames) * 2, 0);
  audio[0] = 32767;
  Freeverb reverb(48'000);
  reverb.set(room, 50, wet, 100);
  reverb.process(audio);
  return audio;
}

} // namespace

TEST_CASE("Freeverb: silence stays exact silence", "[freeverb]") {
  Freeverb reverb(48'000);
  std::vector<std::int16_t> audio(static_cast<std::size_t>(48'000) * 10 * 2, 0);

  reverb.process(audio);

  CHECK(std::all_of(audio.begin(), audio.end(), [](std::int16_t sample) { return sample == 0; }));
}

TEST_CASE("Freeverb: an impulse has a decaying tail", "[freeverb]") {
  const std::vector<std::int16_t> audio = impulse_tail(50, 100, 48'000 * 10);

  const double early = mean_square(audio, 4'800, 24'000);
  const double late = mean_square(audio, 48'000, 96'000);
  const double final = mean_square(audio, 384'000, 480'000);

  CHECK(early > 0.0);
  CHECK(late < early);
  CHECK(final < 1.0);
}

TEST_CASE("Freeverb: fresh instances are bit-identical", "[freeverb]") {
  Freeverb a(48'000), b(48'000);
  a.set(73, 41, 67, 82);
  b.set(73, 41, 67, 82);
  std::vector<std::int16_t> first(48'000 * 2), second;

  std::minstd_rand random(0x12345678);
  std::uniform_int_distribution<int> full_scale(-32768, 32767);
  for (std::int16_t& sample : first) {
    sample = static_cast<std::int16_t>(full_scale(random));
  }
  second = first;

  a.process(first);
  b.process(second);

  CHECK(first == second);
}

TEST_CASE("Freeverb: wetter and larger settings increase tail energy", "[freeverb]") {
  const std::vector<std::int16_t> soft = impulse_tail(50, 20, 48'000 * 3);
  const std::vector<std::int16_t> loud = impulse_tail(50, 100, 48'000 * 3);
  const std::vector<std::int16_t> small = impulse_tail(20, 100, 48'000 * 3);
  const std::vector<std::int16_t> large = impulse_tail(100, 100, 48'000 * 3);

  const double soft_tail = mean_square(soft, 24'000, 96'000);
  const double loud_tail = mean_square(loud, 24'000, 96'000);
  const double small_tail = mean_square(small, 24'000, 96'000);
  const double large_tail = mean_square(large, 24'000, 96'000);

  CHECK(loud_tail > soft_tail);
  CHECK(large_tail > small_tail);
}

TEST_CASE("Freeverb: clear returns to a silent state", "[freeverb]") {
  Freeverb reverb(48'000);
  reverb.set(100, 50, 100, 100);
  std::vector<std::int16_t> audio(static_cast<std::size_t>(48'000) * 2, 0);
  audio[0] = 32767;
  reverb.process(audio);
  reverb.clear();

  std::fill(audio.begin(), audio.end(), 0);
  reverb.process(audio);

  CHECK(std::all_of(audio.begin(), audio.end(), [](std::int16_t sample) { return sample == 0; }));
}
