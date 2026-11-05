// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/htmusic/htmusic.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <vector>

using namespace vitrine::devices;

namespace {

// register addresses for channel `ch`'s first register set
int reg(int ch, int offset) { return 0x700 + ch + offset; }

// waveform 0 a square wave at its loudest: &FF (sign bit set: positive) for the first half, &7F (negative) for the
// second. The amplitude is added in the log domain: &FF + &7F and &7F + &7F both give magnitude &7E, antilog 7775.
void square_wave(HtMusic& m) {
  for (int i = 0; i < 128; ++i) {
    m.ram_write(i, i < 64 ? 0xFF : 0x7F);
  }
}

// one sample: the sixteen channels' steps
void run_sample(HtMusic& m) {
  while (!m.step_channel()) {
  }
}

void start_channel(HtMusic& m, int ch, std::uint32_t freq, std::uint8_t amp, std::uint8_t ctl) {
  m.ram_write(reg(ch, 0x00), static_cast<std::uint8_t>(freq & 0x7E));  // bit 0 clear: enabled
  m.ram_write(reg(ch, 0x10), static_cast<std::uint8_t>(freq >> 8));
  m.ram_write(reg(ch, 0x20), static_cast<std::uint8_t>(freq >> 16));
  m.ram_write(reg(ch, 0x50), 0x00);  // waveform 0
  m.ram_write(reg(ch, 0x60), amp);
  m.ram_write(reg(ch, 0x70), ctl);
}

} // namespace

TEST_CASE("Music 5000 DSP: silent after reset, every channel disabled or at zero", "[sound][htmusic]") {
  HtMusic m;
  for (int i = 0; i < 100; ++i) {
    run_sample(m);
    CHECK(m.left() == 0);
    CHECK(m.right() == 0);
  }
}

TEST_CASE("Music 5000 DSP: a square wave at full amplitude swings +-7775, panned by the control byte",
          "[sound][htmusic]") {
  HtMusic m;
  square_wave(m);
  // frequency: one waveform step (1 << 17 of phase) per sample is 128 samples a cycle
  start_channel(m, 3, 1u << 17, 0x7F, 0x08);  // pan 8: all to the left
  int hi = 0, lo = 0;
  for (int i = 0; i < 256; ++i) {
    run_sample(m);
    hi = std::max(hi, m.left());
    lo = std::min(lo, m.left());
    CHECK(m.right() == 0);
  }
  CHECK(hi == 7775);
  CHECK(lo == -7775);
}

TEST_CASE("Music 5000 DSP: the centre pan splits a channel, and the disable bit silences it", "[sound][htmusic]") {
  HtMusic m;
  square_wave(m);
  start_channel(m, 0, 1u << 17, 0x7F, 0x00);  // pan 0: all to the right
  run_sample(m);
  CHECK(m.left() == 0);
  CHECK(std::abs(m.right()) == 7775);
  m.ram_write(reg(0, 0x70), 0x0C);  // pan 12: 4/6 left
  run_sample(m);
  CHECK(std::abs(m.left()) == 7775 * 4 / 6);
  CHECK(std::abs(m.right()) == 7775 * 2 / 6);
  m.ram_write(reg(0, 0x00), 0x01);  // disabled
  run_sample(m);
  CHECK(m.left() == 0);
  CHECK(m.right() == 0);
}

TEST_CASE("Music 5000 DSP: a quiet amplitude underflows to zero", "[sound][htmusic]") {
  HtMusic m;
  square_wave(m);
  // &80 (positive, the smallest) + amplitude 0 = &80 keeps its sign bit: underflow, clamped to zero
  for (int i = 0; i < 128; ++i) {
    m.ram_write(i, 0x80);
  }
  start_channel(m, 1, 0, 0x00, 0x08);
  run_sample(m);
  CHECK(m.left() == 0);
}

TEST_CASE("Music 5000 DSP state round-trips", "[sound][htmusic]") {
  HtMusic a;
  square_wave(a);
  start_channel(a, 5, 3u << 15, 0x60, 0x0A);
  for (int i = 0; i < 77; ++i) {
    run_sample(a);
  }
  std::vector<std::byte> state;
  auto w = vitrine::emu::StateArchive::writer(state);
  a.sync_state(w);
  HtMusic b;
  auto r = vitrine::emu::StateArchive::reader(state);
  b.sync_state(r);
  for (int i = 0; i < 500; ++i) {
    run_sample(a);
    run_sample(b);
    REQUIRE(a.left() == b.left());
    REQUIRE(a.right() == b.right());
  }
}
