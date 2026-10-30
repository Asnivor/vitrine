// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The 8-bit DAC into a stereo synth: a square wave on one channel sounds there alone; a mono byte moves both.

#include "devices/sound/dac/dac8.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstdlib>
#include <span>

using vitrine::devices::Dac8;
using vitrine::devices::StereoSynth;

namespace {

// The sum of each channel's absolute samples over a frame.
std::pair<long, long> energy(std::span<const std::int16_t> s) {
  long l = 0, r = 0;
  for (std::size_t i = 0; i + 1 < s.size(); i += 2) {
    l += std::abs(s[i]);
    r += std::abs(s[i + 1]);
  }
  return {l, r};
}

} // namespace

TEST_CASE("8-bit DAC: a square wave on the left channel, the right silent", "[dac8]") {
  StereoSynth synth;
  synth.set_rates(1'000'000, 44100);
  Dac8 dac("test");
  dac.set_volume(100);
  for (std::uint32_t t = 0; t < 20000; t += 500) {
    dac.set_left(synth, t, (t / 500) % 2 == 0 ? 0xFF : 0x00);  // 1 kHz
  }
  const auto [l, r] = energy(synth.end_frame(20000));
  CHECK(l > 1'000'000);
  CHECK(r == 0);
  CHECK(dac.left() == 0x00);
  CHECK(dac.right() == 0x80);
}

TEST_CASE("8-bit DAC: a mono byte moves both channels; the middle is silence", "[dac8]") {
  StereoSynth synth;
  synth.set_rates(1'000'000, 44100);
  Dac8 dac("test");
  dac.set_volume(50);
  for (std::uint32_t t = 0; t < 20000; t += 400) {
    dac.set_both(synth, t, (t / 400) % 2 == 0 ? 0xC0 : 0x40);
  }
  const auto [l, r] = energy(synth.end_frame(20000));
  CHECK(l > 100'000);
  CHECK(l == r);
  StereoSynth quiet;
  quiet.set_rates(1'000'000, 44100);
  Dac8 still("still");
  still.set_volume(100);
  still.set_both(quiet, 100, 0x80);
  const auto [ql, qr] = energy(quiet.end_frame(20000));
  CHECK(ql == 0);
  CHECK(qr == 0);
}
