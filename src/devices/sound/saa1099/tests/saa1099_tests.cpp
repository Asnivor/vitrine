// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The SAA 1099 (devices/sound/saa1099): tone periods and Philips' buffered octave/offset rule, the
// noise LFSR, envelopes (shapes, external clock, buffered data), the enveloped level table, sync and
// mute, a frame's clocks against the host's, and a savestate carrying on bit for bit.

#include "devices/sound/saa1099/saa1099.h"
#include "devices/sound/synth/band_limited_synth.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

using namespace vitrine;
using namespace vitrine::devices;

namespace {

// Host and chip on one 8 MHz clock, so a host time is a chip clock; a frame of 160,000 clocks.
constexpr int kClock = 8'000'000;
constexpr int kFrame = 160'000;

struct Rig {
  Saa1099 saa;
  StereoSynth synth;
  Rig(int host_clock = kClock, int frame = kFrame) {
    saa.init(kClock, host_clock, frame);
    synth.set_rates(host_clock, 48'000);
  }
  void write(int reg, int value) {
    saa.write_address(reg);
    saa.write_data(value);
  }
};

} // namespace

TEST_CASE("SAA1099: a tone's half-period is (511 - offset) << (8 - octave) clocks", "[sound][saa1099]") {
  Rig r;
  r.write(28, 0x02);  // sync: the new octave and offset are taken at once
  r.write(16, 3);     // channel 0: octave 3
  r.write(8, 128);    //            offset 128
  r.write(0, 0x0F);   // left 15
  r.write(20, 0x01);  // tone on
  r.write(28, 0x01);  // sync off, sound on
  const int half = (511 - 128) << (8 - 3);
  r.saa.update(r.synth, half - 1);
  CHECK(r.saa.levels().left[0] == 15 * 2 * 16);  // still high
  r.saa.update(r.synth, half);
  CHECK(r.saa.levels().left[0] == 0);
  r.saa.update(r.synth, 2 * half - 1);
  CHECK(r.saa.levels().left[0] == 0);
  r.saa.update(r.synth, 2 * half);
  CHECK(r.saa.levels().left[0] == 480);
  CHECK(r.saa.levels().right[0] == 0);
}

TEST_CASE("SAA1099: new frequency data waits for the half-cycle's end; offset alone waits one more", "[sound][saa1099]") {
  // SAASound's rule (Philips' note): data written while the octave is unchanged is taken a half-cycle
  // later than data written with a new octave.
  const int first = 511 << 8;  // the power-on period runs out before new data counts
  {
    Rig r;
    r.write(0, 0x0F);
    r.write(20, 0x01);
    r.write(28, 0x01);
    r.write(16, 7);   // a new octave...
    r.write(8, 255);  // ...and an offset: both taken at the first half-cycle's end
    r.saa.update(r.synth, first);
    CHECK(r.saa.levels().left[0] == 0);
    const int both = (511 - 255) << 1;
    r.saa.update(r.synth, first + both - 1);
    CHECK(r.saa.levels().left[0] == 0);
    r.saa.update(r.synth, first + both);
    CHECK(r.saa.levels().left[0] == 480);
  }
  {
    Rig r(kClock, 1'000'000);  // (a frame long enough for three half-cycles)
    r.write(0, 0x0F);
    r.write(20, 0x01);
    r.write(28, 0x01);
    r.write(8, 255);  // an offset alone (the octave unchanged): one more half-cycle of the old period
    r.saa.update(r.synth, first);
    CHECK(r.saa.levels().left[0] == 0);
    r.saa.update(r.synth, 2 * first - 1);
    CHECK(r.saa.levels().left[0] == 0);
    r.saa.update(r.synth, 2 * first);
    CHECK(r.saa.levels().left[0] == 480);
    const int offset_only = (511 - 255) << 8;
    r.saa.update(r.synth, 2 * first + offset_only);
    CHECK(r.saa.levels().left[0] == 0);
  }
}

TEST_CASE("SAA1099: the noise generator is an 18-bit LFSR with period 2^18 - 1", "[sound][saa1099]") {
  // The LFSR alone, stepped at its fastest fixed rate: its state comes back after 262,143 steps.
  Rig r(kClock, 256 * 1000);
  r.write(0, 0x0F);
  r.write(21, 0x01);  // channel 0: noise only
  r.write(22, 0x00);  // rate 0: a step every 256 clocks
  r.write(28, 0x01);
  std::vector<int> first;
  for (int i = 1; i <= 1000; ++i) {
    r.saa.update(r.synth, i * 256);
    first.push_back(r.saa.levels().left[0]);
  }
  r.saa.end_frame(r.synth);
  r.synth.end_frame(256 * 1000);
  // 262 frames of 1000 steps bring it to 262,000; then 143 more close the period
  for (int f = 1; f < 262; ++f) {
    r.saa.end_frame(r.synth);
    r.synth.end_frame(256 * 1000);
  }
  for (int i = 1; i <= 143; ++i) {
    r.saa.update(r.synth, i * 256);
  }
  std::vector<int> again;
  for (int i = 144; i < 144 + 1000 && i <= 1000; ++i) {
    r.saa.update(r.synth, i * 256);
    again.push_back(r.saa.levels().left[0]);
  }
  REQUIRE(again.size() == 857);
  // (the register starts at all ones, so its bits above 18 take a few steps to shift out: compare
  // from step 32, where the 18-bit sequence has settled)
  for (std::size_t i = 32; i < again.size(); ++i) {
    INFO("step " << i);
    CHECK(again[i] == first[i]);
  }
  int ones = 0;
  for (const int v : first) {
    ones += v != 0;
  }
  CHECK(ones > 400);
  CHECK(ones < 600);
}

TEST_CASE("SAA1099: an externally clocked envelope steps on each address write", "[sound][saa1099]") {
  Rig r;
  r.write(2, 0xFF);         // channel 2 (enveloped by envelope 0): full level both sides
  r.write(28, 0x01);        // sound on; channel 2's tone and noise off (mix 0: the envelope sounds)
  r.write(24, 0x80 | 0x20 | (3 << 1));  // enabled, external clock, shape 3: repeating decay, 4-bit
  // the measured table's row for level 15 (15 >> 1 = 7), by envelope level
  static constexpr int pdm7[16] = {0, 4, 7, 11, 14, 18, 21, 25, 28, 32, 35, 39, 42, 46, 49, 53};
  // the decay's first level, 15; the channel's mix is 0, so it sounds at (2 - 0) x 4 x the table
  CHECK(r.saa.levels().left[2] == pdm7[15] * 8);
  for (int step = 1; step < 16; ++step) {
    r.saa.write_address(24);  // the external clock
    INFO("step " << step);
    CHECK(r.saa.levels().left[2] == pdm7[15 - step] * 8);
  }
  r.saa.write_address(24);  // the loop: back to 15
  CHECK(r.saa.levels().left[2] == 53 * 4 * 2);
}

TEST_CASE("SAA1099: a single-decay envelope ends at 0, and data written meanwhile waits for the end", "[sound][saa1099]") {
  Rig r;
  r.write(2, 0xFF);
  r.write(28, 0x01);
  r.write(24, 0x80 | 0x20 | (1 << 1));  // shape 1: maximum, held (looping)
  CHECK(r.saa.levels().left[2] == 53 * 8);
  // shape 2 written mid-envelope (its address write is one clock): buffered until point (4)
  r.write(24, 0x80 | 0x20 | (2 << 1));
  CHECK(r.saa.levels().left[2] == 53 * 8);  // still shape 1
  for (int i = 0; i < 15; ++i) {
    r.saa.write_address(24);
  }
  // at the loop point shape 2 (a single decay) starts at 15
  CHECK(r.saa.levels().left[2] == 53 * 8);
  for (int i = 0; i < 16; ++i) {
    r.saa.write_address(24);
  }
  CHECK(r.saa.levels().left[2] == 0);  // ended, and sustained at 0
}

TEST_CASE("SAA1099: the right side inverts with the envelope's mirror bit", "[sound][saa1099]") {
  Rig r;
  r.write(2, 0xFF);
  r.write(28, 0x01);
  r.write(24, 0x80 | 0x20 | (6 << 1) | 1);  // shape 6: single attack (starts at 0), right inverted
  CHECK(r.saa.levels().left[2] == 0);
  CHECK(r.saa.levels().right[2] == 53 * 8);
}

TEST_CASE("SAA1099: sync silences and holds everything; sound-off mutes", "[sound][saa1099]") {
  Rig r;
  r.write(0, 0xFF);
  r.write(20, 0x01);
  r.write(28, 0x00);
  CHECK(r.saa.levels().left[0] == 0);  // not enabled
  r.write(28, 0x01);
  CHECK(r.saa.levels().left[0] == 480);
  r.write(28, 0x03);
  CHECK(r.saa.levels().left[0] == 0);  // sync
  r.saa.update(r.synth, 100'000);
  r.write(28, 0x01);
  CHECK(r.saa.levels().left[0] == 480);  // the tone restarts high
}

TEST_CASE("SAA1099: a frame's clocks follow the host's clock exactly, carrying the fraction", "[sound][saa1099]") {
  // The SAM: 6 MHz CPU, 119,808 T-states a frame, an 8 MHz SAA; 159,744 chip clocks a frame. A tone
  // of half-period 2 x 511 = 1022 clocks then makes exactly 159,744 / 1022 half-cycles a frame over
  // many frames, with no drift.
  Rig r(6'000'000, 119'808);
  r.write(28, 0x02);
  r.write(16, 7);
  r.write(8, 0);
  r.write(0, 0x0F);
  r.write(20, 0x01);
  r.write(28, 0x01);
  // at every frame's end the tone has made exactly floor(clocks / 1022) half-cycles since it started
  for (int f = 1; f <= 100; ++f) {
    r.saa.end_frame(r.synth);
    (void)r.synth.end_frame(119'808);
    const std::int64_t half_cycles = std::int64_t{f} * 159'744 / 1022;
    INFO("frame " << f);
    CHECK(r.saa.levels().left[0] == (half_cycles % 2 == 0 ? 480 : 0));
  }
}

TEST_CASE("SAA1099: a savestate carries on bit for bit", "[sound][saa1099]") {
  const auto program = [](Rig& r) {
    r.write(0, 0x9F);
    r.write(2, 0xF3);
    r.write(16, 0x43);
    r.write(8, 77);
    r.write(9, 200);
    r.write(10, 13);
    r.write(20, 0x07);
    r.write(21, 0x05);
    r.write(22, 0x30);
    r.write(24, 0x80 | (5 << 1) | 1);
    r.write(28, 0x01);
  };
  Rig a;
  program(a);
  for (int f = 0; f < 5; ++f) {
    a.saa.end_frame(a.synth);
    (void)a.synth.end_frame(kFrame);
  }
  std::vector<std::byte> state;
  auto w = emu::StateArchive::writer(state);
  a.saa.sync_state(w);
  a.synth.sync_state(w);
  Rig b;
  auto rd = emu::StateArchive::reader(state);
  b.saa.sync_state(rd);
  b.synth.sync_state(rd);
  for (int f = 0; f < 5; ++f) {
    a.saa.end_frame(a.synth);
    b.saa.end_frame(b.synth);
    const auto sa = a.synth.end_frame(kFrame);
    const std::vector<std::int16_t> va(sa.begin(), sa.end());
    const auto sb = b.synth.end_frame(kFrame);
    const std::vector<std::int16_t> vb(sb.begin(), sb.end());
    CHECK(va == vb);
  }
}
