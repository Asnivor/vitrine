// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/synth/band_limited_synth.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>

using namespace vitrine;
using namespace vitrine::devices;

namespace {

// A 48K Spectrum frame: 69888 T-states at 3.5 MHz.
constexpr int kFrame = 69888;
constexpr double kClock = 3'500'000;

// Counts rising zero crossings of the left channel.
int rising_crossings(const std::vector<std::int16_t>& stereo) {
  int n = 0;
  for (std::size_t i = 2; i < stereo.size(); i += 2) {
    if (stereo[i - 2] < 0 && stereo[i] >= 0) {
      ++n;
    }
  }
  return n;
}

} // namespace

TEST_CASE("StereoSynth produces exactly rate x time samples over many frames", "[sound]") {
  StereoSynth synth;
  synth.set_rates(kClock, 48000);
  std::size_t total = 0;
  for (int f = 0; f < 500; ++f) {
    total += synth.end_frame(kFrame).size() / 2;
  }
  // 500 frames of 69888 T at 3.5 MHz is 9.984 s: 479232 samples, within one.
  const double expected = 500.0 * kFrame / kClock * 48000;
  CHECK(std::abs(static_cast<double>(total) - expected) <= 1.0);
}

TEST_CASE("Beeper square wave has the right pitch and level", "[sound]") {
  StereoSynth synth;
  synth.set_rates(kClock, 48000);
  OneBitBeeper beeper("test");
  beeper.set_volume(100);
  std::vector<std::int16_t> all;
  // 1 kHz: toggle every 1750 T-states.
  std::int64_t k = 0;
  for (int f = 0; f < 100; ++f) {
    const std::int64_t frame_start = static_cast<std::int64_t>(f) * kFrame;
    for (; k * 1750 < frame_start + kFrame; ++k) {
      beeper.set_level(synth, static_cast<std::uint32_t>(k * 1750 - frame_start), k % 2 == 1);
    }
    const auto out = synth.end_frame(kFrame);
    all.insert(all.end(), out.begin(), out.end());
  }
  // Skip the DC filter's settling; ~1 kHz over the remaining ~1.5 s.
  const std::vector<std::int16_t> tail(all.begin() + 48000 * 2 / 2, all.end());
  const double seconds = static_cast<double>(tail.size() / 2) / 48000.0;
  const double hz = rising_crossings(tail) / seconds;
  CHECK(std::abs(hz - 1000.0) < 5.0);
  int peak = 0;
  for (std::size_t i = 0; i < tail.size(); i += 2) {
    peak = std::max(peak, std::abs(static_cast<int>(tail[i])));
  }
  // +/- half of 10900 after the DC blocker centres it.
  CHECK(peak > 4500);
  CHECK(peak < 7000);
}

TEST_CASE("AY tone channel plays the programmed pitch", "[sound]") {
  StereoSynth synth;
  synth.set_rates(kClock, 48000);
  Ay3891x ay;
  ay.init(1'773'400, 3'500'000, kFrame);
  // Tone A period 0x100: 1773400 / (16 * 256) = 433 Hz; mixer: tone A only; volume 15.
  auto set = [&](int reg, int val) {
    ay.select_register(reg);
    ay.write(val);
  };
  set(0, 0x00);
  set(1, 0x01);
  set(7, 0x3E);
  set(8, 0x0F);
  std::vector<std::int16_t> all;
  for (int f = 0; f < 100; ++f) {
    ay.end_frame(synth);
    const auto out = synth.end_frame(kFrame);
    all.insert(all.end(), out.begin(), out.end());
  }
  const std::vector<std::int16_t> tail(all.begin() + 48000, all.end());
  const double seconds = static_cast<double>(tail.size() / 2) / 48000.0;
  const double hz = rising_crossings(tail) / seconds;
  CHECK(std::abs(hz - 1'773'400.0 / (16 * 256)) < 3.0);
}

TEST_CASE("A sound savestate continues the output bit for bit", "[sound]") {
  auto run = [](StereoSynth& synth, Ay3891x& ay, OneBitBeeper& beeper, int frames, std::vector<std::int16_t>& out) {
    for (int f = 0; f < frames; ++f) {
      for (int t = 0; t < kFrame; t += 997) {
        beeper.set_level(synth, static_cast<std::uint32_t>(t), (t / 997) % 3 == 0);
      }
      ay.select_register(0);
      ay.write(0x40 + f);
      ay.end_frame(synth);
      const auto s = synth.end_frame(kFrame);
      out.insert(out.end(), s.begin(), s.end());
    }
  };
  auto make = [](StereoSynth& synth, Ay3891x& ay, OneBitBeeper& beeper) {
    synth.set_rates(kClock, 48000);
    ay.init(1'773'400, 3'500'000, kFrame);
    for (const auto& [r, v] : {std::pair{7, 0x30}, {8, 0x0C}, {9, 0x10}, {11, 0x40}, {13, 0x0E}}) {
      ay.select_register(r);
      ay.write(v);
    }
    beeper.set_volume(80);
  };

  StereoSynth s1;
  Ay3891x a1;
  OneBitBeeper b1("t");
  make(s1, a1, b1);
  std::vector<std::int16_t> warm, rest1;
  run(s1, a1, b1, 10, warm);
  std::vector<std::byte> state;
  {
    auto ar = emu::StateArchive::writer(state);
    s1.sync_state(ar);
    a1.sync_state(ar);
    b1.sync_state(ar);
  }
  run(s1, a1, b1, 10, rest1);

  StereoSynth s2;
  Ay3891x a2;
  OneBitBeeper b2("t");
  make(s2, a2, b2);
  {
    auto ar = emu::StateArchive::reader(state);
    s2.sync_state(ar);
    a2.sync_state(ar);
    b2.sync_state(ar);
  }
  std::vector<std::int16_t> rest2;
  run(s2, a2, b2, 10, rest2);
  CHECK(rest1 == rest2);
}

// The noise channel sounds: noise alone on channel A swings its output through the frame, and keeps
// doing so (the LFSR never settles; a start at all ones once silenced it for good).
TEST_CASE("AY noise channel makes noise", "[sound]") {
  StereoSynth synth;
  synth.set_rates(kClock, 48000);
  Ay3891x ay;
  ay.init(1'773'400, 3'500'000, kFrame);
  auto set = [&](int reg, int val) {
    ay.select_register(reg);
    ay.write(val);
  };
  set(6, 0x05);  // noise period 5
  set(7, 0x37);  // mixer: noise on A only
  set(8, 0x0F);  // volume 15
  for (int f = 0; f < 50; ++f) {
    ay.end_frame(synth);
    const auto out = synth.end_frame(kFrame);
    if (f < 10 && f % 3 != 0) {
      continue;
    }
    int changes = 0;
    for (std::size_t i = 2; i < out.size(); i += 2) {
      changes += std::abs(out[i] - out[i - 2]) > 200 ? 1 : 0;
    }
    INFO("frame " << f);
    CHECK(changes > 200);  // ~960 samples a frame, white noise at ~22 kHz steps
  }
}

namespace {

// A frame of one AY's output with these registers set, its left channel's peak-to-peak swing over frames 5-9.
struct AyRun {
  std::vector<std::int16_t> out;
  int swing = 0;
};
AyRun run_ay(Ay3891x::Variant variant, std::initializer_list<std::pair<int, int>> regs) {
  StereoSynth synth;
  synth.set_rates(kClock, 48000);
  Ay3891x ay;
  ay.set_variant(variant);
  ay.init(1'773'400, 3'500'000, kFrame);
  for (const auto& [reg, val] : regs) {
    ay.select_register(reg);
    ay.write(val);
  }
  AyRun r;
  int lo = 0, hi = 0;
  for (int f = 0; f < 10; ++f) {
    ay.end_frame(synth);
    const auto out = synth.end_frame(kFrame);
    if (f >= 5) {
      for (std::size_t i = 0; i < out.size(); i += 2) {
        lo = std::min<int>(lo, out[i]);
        hi = std::max<int>(hi, out[i]);
      }
      r.out.insert(r.out.end(), out.begin(), out.end());
    }
  }
  r.swing = hi - lo;
  return r;
}

} // namespace

// A noise period of 0 runs as 1 (ayumi's model of the chip), not twice as fast.
TEST_CASE("AY noise period 0 runs as period 1", "[sound]") {
  const auto zero = run_ay(Ay3891x::Variant::AY_3_8912, {{6, 0}, {7, 0x37}, {8, 0x0F}});
  const auto one = run_ay(Ay3891x::Variant::AY_3_8912, {{6, 1}, {7, 0x37}, {8, 0x0F}});
  CHECK(zero.out == one.out);
}

// The YM2149's measured DAC (ayumi's): its quiet levels are quieter than the AY's, its loudest the same.
TEST_CASE("YM2149 levels: measured, quieter than the AY's at the bottom", "[sound]") {
  // a 1 kHz-ish tone on A alone, at fixed volume v
  const auto tone = [](Ay3891x::Variant v, int volume) {
    return run_ay(v, {{0, 0x6F}, {1, 0}, {7, 0x3E}, {8, volume}}).swing;
  };
  const int ay1 = tone(Ay3891x::Variant::AY_3_8912, 1), ym1 = tone(Ay3891x::Variant::YM2149, 1);
  const int ay15 = tone(Ay3891x::Variant::AY_3_8912, 15), ym15 = tone(Ay3891x::Variant::YM2149, 15);
  CHECK(ym1 > 0);
  CHECK(ym1 < ay1);  // 0x01FA against the AY's 0x0340
  CHECK(std::abs(ym15 - ay15) <= ay15 / 50);
}
