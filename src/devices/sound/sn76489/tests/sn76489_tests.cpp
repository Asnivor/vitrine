// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/sn76489/sn76489.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <vector>

using vitrine::devices::Sn76489;
using vitrine::devices::StereoSynth;

namespace {

void write(Sn76489& sn, StereoSynth& out, std::uint8_t v, std::uint32_t& t) {
  sn.tick(true, v, out, t++);
}

} // namespace

TEST_CASE("Sn76489: a tone's half period is its register value in ticks", "[sn76489]") {
  Sn76489 sn;
  StereoSynth out;
  out.set_rates(250000.0, 48000.0);
  std::uint32_t t = 0;
  // silence everything, then tone 1: period 5, loudest
  for (const int v : {0x9F, 0xBF, 0xDF, 0xFF}) {
    write(sn, out, static_cast<std::uint8_t>(v), t);
  }
  write(sn, out, 0x85, t);  // latch tone 1, low nibble 5
  write(sn, out, 0x00, t);  // high bits 0
  write(sn, out, 0x90, t);  // volume: loudest
  // the counter runs out the period it loaded at power-on (1023) before the new one takes
  for (int i = 0; i < 1100; ++i) {
    sn.tick(false, 0, out, t++);
  }
  std::vector<int> levels;
  for (int i = 0; i < 40; ++i) {
    sn.tick(false, 0, out, t++);
    levels.push_back(sn.outputs()[0]);
  }
  // find edges
  std::vector<int> edges;
  for (std::size_t i = 1; i < levels.size(); ++i) {
    if (levels[i] != levels[i - 1]) {
      edges.push_back(static_cast<int>(i));
    }
  }
  REQUIRE(edges.size() >= 3);
  CHECK(edges[1] - edges[0] == 5);
  CHECK(edges[2] - edges[1] == 5);
}

TEST_CASE("Sn76489: the Game Gear's register puts a tone on one side", "[sn76489]") {
  Sn76489 sn;
  StereoSynth out;
  out.set_rates(250000.0, 48000.0);
  std::uint32_t t = 0;
  for (const int v : {0x85, 0x00, 0x90, 0xBF, 0xDF, 0xFF}) { // the first tone alone
    write(sn, out, static_cast<std::uint8_t>(v), t);
  }
  sn.set_panning(0x10); // on the left
  for (int tick = 0; tick < 5000; ++tick) {
    sn.tick(false, 0, out, t++);
  }
  const auto samples = out.end_frame(t);
  int left = 0;
  int right = 0;
  for (std::size_t sample = samples.size() / 4 * 2; sample + 1 < samples.size(); sample += 2) {
    left += std::abs(samples[sample]);
    right += std::abs(samples[sample + 1]);
  }
  CHECK(left > 0);
  CHECK(right < left / 10);
}

TEST_CASE("Sn76489: power-on beeps, and the MOS's silence stops it", "[sn76489]") {
  Sn76489 sn;
  StereoSynth out;
  out.set_rates(250000.0, 48000.0);
  CHECK(sn.attenuation(0) == 0);
  CHECK(sn.period(0) == 1023);
  std::uint32_t t = 0;
  for (const int v : {0x9F, 0xBF, 0xDF, 0xFF}) {
    write(sn, out, static_cast<std::uint8_t>(v), t);
  }
  for (int i = 0; i < 4; ++i) {
    CHECK(sn.attenuation(i) == 15);
  }
}

TEST_CASE("Sn76489: white noise is the 15-bit LFSR, reset by a noise write", "[sn76489]") {
  Sn76489 a, b;
  StereoSynth out;
  out.set_rates(250000.0, 48000.0);
  std::uint32_t t = 0;
  write(a, out, 0xE4, t);  // white noise, fastest
  write(b, out, 0xE4, t);
  std::vector<int> sa, sb;
  for (int i = 0; i < 20000; ++i) {
    a.tick(false, 0, out, t);
    b.tick(false, 0, out, t++);
    sa.push_back(a.outputs()[3]);
    sb.push_back(b.outputs()[3]);
  }
  CHECK(sa == sb);
  // not stuck
  int changes = 0;
  for (std::size_t i = 1; i < sa.size(); ++i) {
    changes += sa[i] != sa[i - 1] ? 1 : 0;
  }
  CHECK(changes > 20);
}

TEST_CASE("Sn76489: the restore bytes put another chip in the same state", "[sn76489]") {
  Sn76489 a, b;
  StereoSynth out;
  out.set_rates(250000.0, 48000.0);
  std::uint32_t t = 0;
  for (const int v : {0x8A, 0x23, 0x94, 0xA1, 0x3F, 0xB9, 0xC0, 0x05, 0xD2, 0xE6, 0xF7, 0x81, 0x12}) {
    write(a, out, static_cast<std::uint8_t>(v), t);
  }
  for (const auto v : a.restore_bytes()) {
    b.write_byte(v);
  }
  for (int c = 0; c < 4; ++c) {
    INFO(c);
    CHECK(b.period(c) == a.period(c));
    CHECK(b.attenuation(c) == a.attenuation(c));
  }
  CHECK(a.period(0) == 0x121);  // latched &1, then &12's data byte: &12 << 4 | 1
  CHECK(a.period(2) == 0x050);
}

TEST_CASE("Sn76489: the variants: the noise taps and length, and what a period of 0 is", "[sn76489]") {
  StereoSynth out;
  out.set_rates(250000.0, 48000.0);
  const auto noise = [&](int feedback, int width) {
    Sn76489 sn;
    sn.set_variant(feedback, width, true);
    sn.reset(false);
    sn.write_byte(0xF0);  // the noise at full volume
    sn.write_byte(0xE4);  // white, fastest
    std::vector<int> seq;
    for (int i = 0; i < 40000; ++i) {
      sn.tick(false, 0, out, 0);
      seq.push_back(sn.outputs()[3]);
    }
    return seq;
  };
  CHECK(noise(0x0003, 15) == noise(0x0003, 15));
  CHECK(noise(0x0003, 15) != noise(0x0009, 16));  // the BBC's and Sega's sequences differ

  // a period of 0: 1024 ticks (the SN76489AN), or 1
  for (const bool zero_is_1024 : {true, false}) {
    Sn76489 sn;
    sn.set_variant(0x0003, 15, zero_is_1024);
    sn.reset(false);
    sn.write_byte(0x80);  // tone 1, period 0
    sn.write_byte(0x00);
    sn.write_byte(0x90);
    for (int i = 0; i < 1100; ++i) {
      sn.tick(false, 0, out, 0);  // past the power-on period's run
    }
    int flips = 0;
    int last = sn.outputs()[0];
    for (int i = 0; i < 2048; ++i) {
      sn.tick(false, 0, out, 0);
      flips += sn.outputs()[0] != last ? 1 : 0;
      last = sn.outputs()[0];
    }
    INFO(zero_is_1024);
    CHECK(flips == (zero_is_1024 ? 2 : 2048));
  }
}
