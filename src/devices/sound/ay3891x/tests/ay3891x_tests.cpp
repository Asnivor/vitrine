// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <utility>
#include <vector>

using vitrine::devices::Ay3891x;
using vitrine::devices::StereoSynth;

namespace {

constexpr int kHostClock = 1'600'000;
constexpr int kFrame = 1'600;

void write(Ay3891x& ay, int reg, int value) {
  ay.select_register(reg);
  ay.write(value);
}

Ay3891x make_ay(int frame_length = kFrame) {
  Ay3891x ay;
  ay.set_variant(Ay3891x::Variant::AY_3_8912);
  ay.set_pan(Ay3891x::Pan::Mono);
  ay.init(kHostClock, kHostClock, frame_length);
  return ay;
}

StereoSynth make_synth() {
  StereoSynth synth;
  synth.set_rates(kHostClock, 48000);
  return synth;
}

std::vector<std::int16_t> run(Ay3891x& ay, StereoSynth& synth, int frame_length, int frames) {
  std::vector<std::int16_t> samples;
  for (int frame = 0; frame < frames; ++frame) {
    ay.end_frame(synth);
    const auto output = synth.end_frame(static_cast<std::uint32_t>(frame_length));
    samples.insert(samples.end(), output.begin(), output.end());
  }
  return samples;
}

int rising_crossings(const std::vector<std::int16_t>& stereo) {
  int crossings = 0;
  for (std::size_t i = 2; i < stereo.size(); i += 2) {
    if (stereo[i - 2] < 0 && stereo[i] >= 0) {
      ++crossings;
    }
  }
  return crossings;
}

double left_peak(const std::vector<std::int16_t>& stereo) {
  int peak = 0;
  for (std::size_t i = 0; i < stereo.size(); i += 2) {
    peak = std::max(peak, std::abs(static_cast<int>(stereo[i])));
  }
  return static_cast<double>(peak);
}

int sample_changes(const std::vector<std::int16_t>& stereo) {
  int changes = 0;
  for (std::size_t i = 2; i < stereo.size(); i += 2) {
    if (stereo[i] != stereo[i - 2]) {
      ++changes;
    }
  }
  return changes;
}

std::vector<std::int16_t> tail(const std::vector<std::int16_t>& stereo) {
  const auto begin = stereo.size() >= 2 ? stereo.size() / 2 : 0;
  return std::vector<std::int16_t>(stereo.begin() + static_cast<std::ptrdiff_t>(begin), stereo.end());
}

// The chip's own output level over time: StereoSynth ends in a one-pole DC blocker
// (y[n] = x[n] - x[n-1] + p * y[n-1], band_limited_synth.cpp), so the level is recovered by undoing it.
// Rounding to 16 bits adds a little drift, so keep the windows short (tens of milliseconds).
std::vector<double> levels(const std::vector<std::int16_t>& stereo) {
  const double pole = 0x1.ffaa3ddc61fb0p-1;  // the 48 kHz pole set_rates uses
  std::vector<double> out;
  double level = 0.0;
  double previous = 0.0;
  for (std::size_t i = 0; i < stereo.size(); i += 2) {
    const double y = static_cast<double>(stereo[i]);
    level += y - pole * previous;
    previous = y;
    out.push_back(level);
  }
  return out;
}

// The level `ms` milliseconds in (48 samples a millisecond).
double at_ms(const std::vector<double>& level, double ms) { return level.at(static_cast<std::size_t>(ms * 48.0)); }

} // namespace

TEST_CASE("AY register writes implement the real chip masks", "[ay3891x]") {
  Ay3891x ay = make_ay();
  // AY-3-8910/8912 register widths: the datasheet leaves coarse tone, noise, envelope and
  // volume fields as the masks below, while the fine-period and port registers are eight bits.
  constexpr std::array<std::pair<int, int>, 16> kMasks{{
      {0, 0xFF}, {1, 0x0F}, {2, 0xFF}, {3, 0x0F}, {4, 0xFF}, {5, 0x0F},
      {6, 0x1F}, {7, 0xFF}, {8, 0x1F}, {9, 0x1F}, {10, 0x1F},
      {11, 0xFF}, {12, 0xFF}, {13, 0x0F}, {14, 0xFF}, {15, 0xFF},
  }};
  for (const auto [reg, mask] : kMasks) {
    write(ay, reg, 0xFF);
    INFO(reg);
    CHECK(ay.read() == mask);
  }
}

TEST_CASE("AY tone A period follows clock divided by sixteen times period", "[ay3891x]") {
  // 1.6 MHz / (16 x period): periods 50, 100 and 200 give 2000, 1000 and 500 Hz.
  for (const int period : {50, 100, 200}) {
    Ay3891x ay = make_ay();
    StereoSynth synth = make_synth();
    write(ay, 0, period & 0xFF);
    write(ay, 1, (period >> 8) & 0x0F);
    write(ay, 7, 0x3E);  // tone A enabled; tones B and C and all noise disabled
    write(ay, 8, 0x0F);

    const auto second_half = tail(run(ay, synth, kFrame, 2000));  // the last second
    const double expected = kHostClock / (16.0 * period);
    INFO(period);
    CHECK(std::abs(rising_crossings(second_half) - expected) <= expected * 0.01);
  }
}

TEST_CASE("AY channels B and C follow the same tone rule, and Stereo pan splits them", "[ay3891x]") {
  // The Gamate's wiring: A hard left, B hard right, C at half in both. Each channel also gets the tone A test's
  // frequency check on the side it is heard.
  struct Measured {
    int left = 0;
    int right = 0;
    int left_crossings = 0;
    int right_crossings = 0;
  };
  const auto measure = [](int channel) {
    constexpr int kPeriod = 200;
    Ay3891x ay;
    ay.set_variant(Ay3891x::Variant::AY_3_8912);
    ay.set_pan(Ay3891x::Pan::Stereo);
    ay.init(kHostClock, kHostClock, kFrame);
    StereoSynth synth = make_synth();
    write(ay, channel * 2, kPeriod & 0xFF);
    write(ay, channel * 2 + 1, (kPeriod >> 8) & 0x0F);
    const std::array<int, 3> kMixer{0x3E, 0x3D, 0x3B}; // only A, only B, only C
    write(ay, 7, kMixer.at(static_cast<std::size_t>(channel)));
    write(ay, 8 + channel, 0x0F);
    const auto samples = tail(run(ay, synth, kFrame, 2000));
    Measured measured;
    for (std::size_t i = 0; i + 3 < samples.size(); i += 2) {
      measured.left = std::max(measured.left, std::abs(static_cast<int>(samples[i])));
      measured.right = std::max(measured.right, std::abs(static_cast<int>(samples[i + 1])));
      if (samples[i] < 0 && samples[i + 2] >= 0) {
        ++measured.left_crossings;
      }
      if (samples[i + 1] < 0 && samples[i + 3] >= 0) {
        ++measured.right_crossings;
      }
    }
    return measured;
  };
  const double expected = kHostClock / (16.0 * 200);
  const Measured a = measure(0);
  const Measured b = measure(1);
  const Measured c = measure(2);
  CHECK(a.left > 500);
  CHECK(a.right * 8 < a.left);
  CHECK(std::abs(a.left_crossings - expected) <= expected * 0.01);
  CHECK(b.right > 500);
  CHECK(b.left * 8 < b.right);
  CHECK(std::abs(b.right_crossings - expected) <= expected * 0.01);
  CHECK(c.left > 250);
  CHECK(c.right > 250);
  CHECK(std::abs(c.left - c.right) < c.left / 4);
  CHECK(std::abs(c.left * 2 - a.left) < a.left / 4);
  CHECK(std::abs(c.left_crossings - expected) <= expected * 0.01);
  CHECK(std::abs(c.right_crossings - expected) <= expected * 0.01);
}

TEST_CASE("AY tone period 0 behaves as period 1", "[ay3891x]") {
  const auto tone = [](int period) {
    Ay3891x ay = make_ay();
    StereoSynth synth = make_synth();
    write(ay, 0, period);
    write(ay, 7, 0x3E);
    write(ay, 8, 0x0F);
    return run(ay, synth, kFrame, 50);
  };
  CHECK(tone(0) == tone(1));
}

TEST_CASE("AY mixer: a channel with tone and noise off holds its level; tone on toggles", "[ay3891x]") {
  Ay3891x ay = make_ay();
  StereoSynth synth = make_synth();
  write(ay, 7, 0x3F);  // tone and noise disabled on every channel: the output is the volume
  write(ay, 8, 0x0F);
  const auto level = levels(run(ay, synth, kFrame, 30));
  CHECK(at_ms(level, 5) > 1000.0);
  CHECK(std::abs(at_ms(level, 25) - at_ms(level, 5)) < at_ms(level, 5) * 0.02);

  Ay3891x toned = make_ay();
  StereoSynth toned_synth = make_synth();
  write(toned, 0, 128);
  write(toned, 7, 0x3E);
  write(toned, 8, 0x0F);
  CHECK(rising_crossings(tail(run(toned, toned_synth, kFrame, 100))) > 20);
}

TEST_CASE("AY fixed channel amplitudes rise monotonically", "[ay3891x]") {
  double previous = -1.0;
  for (int amplitude = 0; amplitude <= 15; ++amplitude) {
    Ay3891x ay = make_ay();
    StereoSynth synth = make_synth();
    write(ay, 7, 0x3F);
    write(ay, 8, amplitude);
    const double level = at_ms(levels(run(ay, synth, kFrame, 10)), 5);
    INFO(amplitude);
    if (amplitude == 0) {
      CHECK(std::abs(level) < 50.0);
    } else {
      CHECK(level > previous);
    }
    previous = level;
  }
}

namespace {

// Channel A's level on the envelope with `shape`, R11/R12 = 100: one ramp takes 256 x 100 / 1.6 MHz = 16 ms
// (Ay3891x's divider_e: 32 steps of 8 x period chip clocks).
std::vector<double> envelope(int shape) {
  Ay3891x ay = make_ay();
  StereoSynth synth = make_synth();
  write(ay, 7, 0x3F);
  write(ay, 8, 0x10);  // channel A on the envelope
  write(ay, 11, 100);
  write(ay, 12, 0);
  write(ay, 13, shape);
  return levels(run(ay, synth, kFrame, 60));
}

double full_scale() {
  Ay3891x ay = make_ay();
  StereoSynth synth = make_synth();
  write(ay, 7, 0x3F);
  write(ay, 8, 0x0F);
  return at_ms(levels(run(ay, synth, kFrame, 10)), 5);
}

enum class Ramp { Down, Up, Low, High };

Ramp ramp(const std::vector<double>& level, double start_ms, double max) {
  const double early = at_ms(level, start_ms + 3);
  const double late = at_ms(level, start_ms + 13);
  if (early < max * 0.05 && late < max * 0.05) {
    return Ramp::Low;
  }
  if (early > max * 0.9 && late > max * 0.9) {
    return Ramp::High;
  }
  return early > late ? Ramp::Down : Ramp::Up;
}

} // namespace

TEST_CASE("AY envelope shapes follow the datasheet", "[ay3891x]") {
  // The datasheet's sixteen shapes, as the first three 16 ms ramps: 0-3 and 9 fall then hold at 0;
  // 4-7 and 15 rise then drop to 0; 8 repeats falling saws; 10 is a triangle starting down; 11 falls then
  // holds at the top; 12 repeats rising saws; 13 rises and holds; 14 is a triangle starting up.
  using enum Ramp;
  constexpr std::array<std::array<Ramp, 3>, 16> kShapes{{
      {Down, Low, Low}, {Down, Low, Low}, {Down, Low, Low}, {Down, Low, Low},
      {Up, Low, Low}, {Up, Low, Low}, {Up, Low, Low}, {Up, Low, Low},
      {Down, Down, Down}, {Down, Low, Low}, {Down, Up, Down}, {Down, High, High},
      {Up, Up, Up}, {Up, High, High}, {Up, Down, Up}, {Up, Low, Low},
  }};
  const double max = full_scale();
  for (int shape = 0; shape <= 15; ++shape) {
    const auto level = envelope(shape);
    INFO("shape " << shape);
    for (std::size_t r = 0; r < 3; ++r) {
      INFO("ramp " << r);
      CHECK(ramp(level, 16.0 * static_cast<double>(r), max) == kShapes[static_cast<std::size_t>(shape)][r]);
    }
  }
}

TEST_CASE("AY writing R13 restarts the envelope", "[ay3891x]") {
  Ay3891x ay = make_ay();
  StereoSynth synth = make_synth();
  write(ay, 7, 0x3F);
  write(ay, 8, 0x10);
  write(ay, 11, 100);
  write(ay, 13, 13);  // rise, then hold at the top
  auto all = run(ay, synth, kFrame, 30);
  write(ay, 13, 13);  // the same shape again: back to the bottom of the ramp
  const auto after = run(ay, synth, kFrame, 10);
  all.insert(all.end(), after.begin(), after.end());
  const auto level = levels(all);
  const double max = full_scale();
  CHECK(at_ms(level, 28) > max * 0.9);
  CHECK(at_ms(level, 31) < max * 0.3);
}

TEST_CASE("AY noise is nonconstant, deterministic, and slows with period", "[ay3891x]") {
  const auto noise = [](int period) {
    Ay3891x ay = make_ay();
    StereoSynth synth = make_synth();
    write(ay, 6, period);
    write(ay, 7, 0x37); // noise A enabled; all tones and other noise channels disabled
    write(ay, 8, 0x0F);
    return run(ay, synth, kFrame, 100);
  };
  const auto first = noise(1);
  const auto second = noise(1);
  const auto slow = noise(16);

  CHECK(first == second);
  const auto first_tail = tail(first);
  const auto slow_tail = tail(slow);
  CHECK(sample_changes(first_tail) > 20);
  CHECK(sample_changes(slow_tail) < sample_changes(first_tail));
}

TEST_CASE("AY savestate restores an envelope without changing output", "[ay3891x]") {
  Ay3891x first = make_ay();
  Ay3891x restored = make_ay();
  StereoSynth first_synth = make_synth();
  StereoSynth restored_synth = make_synth();

  for (Ay3891x* ay : {&first, &restored}) {
    write(*ay, 7, 0x3F);
    write(*ay, 10, 0x10);
    write(*ay, 11, 1);
    write(*ay, 12, 0);
    write(*ay, 13, 10);
  }

  const auto warm = run(first, first_synth, kFrame, 20);
  CHECK_FALSE(warm.empty());

  std::vector<std::byte> state;
  {
    auto archive = vitrine::emu::StateArchive::writer(state);
    first.sync_state(archive);
    first_synth.sync_state(archive);
  }
  const auto expected = run(first, first_synth, kFrame, 20);

  {
    auto archive = vitrine::emu::StateArchive::reader(state);
    restored.sync_state(archive);
    restored_synth.sync_state(archive);
  }
  const auto actual = run(restored, restored_synth, kFrame, 20);
  CHECK(actual == expected);
}

TEST_CASE("AY output disconnected is silent, and the generators run on", "[ay3891x]") {
  Ay3891x ay = make_ay();
  Ay3891x always = make_ay();
  StereoSynth synth = make_synth();
  StereoSynth always_synth = make_synth();
  for (Ay3891x* chip : {&ay, &always}) {
    write(*chip, 0, 50);
    write(*chip, 7, 0x3E);
    write(*chip, 8, 0x0F);
  }
  ay.set_output_connected(false);
  CHECK(left_peak(run(ay, synth, kFrame, 50)) == 0.0);
  run(always, always_synth, kFrame, 50);
  ay.set_output_connected(true);
  const auto heard = tail(run(ay, synth, kFrame, 400));
  const auto expected = tail(run(always, always_synth, kFrame, 400));
  CHECK(left_peak(heard) > 1000.0);
  CHECK(std::abs(rising_crossings(heard) - rising_crossings(expected)) <= 1);
}

TEST_CASE("AY-3-8914: its order of the registers, and the envelope by halves", "[ay3891x]") {
  std::array<bool, 16> seen{};
  for (int address = 0; address < 16; ++address) {
    seen[static_cast<std::size_t>(Ay3891x::ay8914_register(address))] = true;
  }
  CHECK(std::ranges::all_of(seen, [](bool one) { return one; }));
  CHECK(Ay3891x::ay8914_register(4) == 1);
  CHECK(Ay3891x::ay8914_register(8) == 7);

  // An envelope that stays at its top, through each of the three
  const auto peak = [](int part) {
    Ay3891x ay = make_ay();
    ay.set_variant(Ay3891x::Variant::AY_3_8914);
    StereoSynth synth = make_synth();
    write(ay, 0, 50);
    write(ay, 7, 0x3E);
    write(ay, 11, 1);
    write(ay, 13, 0x0D);
    write(ay, 8, part << 4);
    CHECK(ay.read() == part << 4);
    return left_peak(tail(run(ay, synth, kFrame, 400)));
  };
  CHECK(peak(3) > peak(2));
  CHECK(peak(2) > peak(1));
  CHECK(peak(1) > 0.0);
}
