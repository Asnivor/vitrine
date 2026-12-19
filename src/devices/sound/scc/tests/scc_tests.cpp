// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The SCC: its registers read and write as documented, a channel steps through its wavetable at clock / (period + 1)
// per sample, channels 4 and 5 share a table, and only enabled channels sound.

#include "devices/sound/scc/scc.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::devices::Scc;
using vitrine::devices::StereoSynth;

TEST_CASE("SCC registers: wavetables read back, the rest reads &FF", "[scc]") {
  Scc scc;
  StereoSynth synth;
  synth.set_rates(3'579'545.0, 48000.0);
  scc.reset();
  scc.write(0x05, 0x7F, synth, 0);
  scc.write(0x65, 0x80, synth, 0);
  CHECK(scc.read(0x05) == 0x7F);
  CHECK(scc.read(0x65) == 0x80);
  scc.write(0x80, 0x34, synth, 0);
  scc.write(0x81, 0x12, synth, 0); // (the high nibble only)
  CHECK(scc.period(0) == 0x234);
  scc.write(0x9A, 0x1F, synth, 0); // (&90-&9F mirror &80-&8F)
  CHECK(scc.volume(0) == 0x0F);
  scc.write(0x8F, 0xFF, synth, 0);
  CHECK(scc.enables() == 0x1F);
  CHECK(scc.read(0x80) == 0xFF);
  CHECK(scc.read(0x8F) == 0xFF);
  CHECK(scc.read(0xE0) == 0xFF);
}

TEST_CASE("SCC channels step through their wavetable at clock / (period + 1)", "[scc]") {
  Scc scc;
  StereoSynth synth;
  synth.set_rates(3'579'545.0, 48000.0);
  scc.reset();
  for (int i = 0; i < 32; ++i) {
    scc.write(static_cast<std::uint8_t>(i), static_cast<std::uint8_t>(i * 4), synth, 0);
  }
  scc.write(0x80, 99, synth, 0); // a sample every 100 clocks
  scc.write(0x8A, 15, synth, 0);
  scc.write(0x8F, 0x01, synth, 0);
  scc.update(synth, 100 * 10);
  CHECK(scc.position(0) == 10);
  scc.update(synth, 100 * 40);
  CHECK(scc.position(0) == 40 % 32);
  // the level follows the sample times the volume
  CHECK(scc.level() != 0);
  scc.end_frame(synth, 100 * 40);
  CHECK(scc.position(0) == 8);
}

TEST_CASE("SCC channels 4 and 5 share the fourth wavetable; disabled channels are silent", "[scc]") {
  Scc scc;
  StereoSynth synth;
  synth.set_rates(3'579'545.0, 48000.0);
  scc.reset();
  for (int i = 0; i < 32; ++i) {
    scc.write(static_cast<std::uint8_t>(0x60 + i), 0x40, synth, 0);
  }
  scc.write(0x8E, 15, synth, 0); // channel 5's volume
  scc.write(0x8F, 0x00, synth, 0);
  CHECK(scc.level() == 0);
  scc.write(0x8F, 0x10, synth, 0); // channel 5 on: it plays the fourth table
  CHECK(scc.level() > 0);
  const int one = scc.level();
  scc.write(0x8D, 15, synth, 0);
  scc.write(0x8F, 0x18, synth, 0); // and channel 4, the same table
  CHECK(scc.level() == 2 * one);
}

TEST_CASE("SCC+ has separate wavetables and its own register map", "[scc]") {
  Scc scc;
  StereoSynth synth;
  synth.set_rates(3'579'545.0, 48000.0);
  scc.reset();
  scc.set_scc_plus(true);

  scc.write(0x60, 0x40, synth, 0); // channel 4's wavetable
  scc.write(0x80, 0x7F, synth, 0); // channel 5's separate wavetable
  CHECK(scc.read(0x60) == 0x40);
  CHECK(scc.read(0x80) == 0x7F);

  scc.write(0xA8, 99, synth, 0); // the fifth channel's period, low and high
  scc.write(0xA9, 0, synth, 0);
  scc.write(0xAE, 15, synth, 0); // the fifth channel's volume
  scc.write(0xAF, 0x10, synth, 0);
  CHECK(scc.period(4) == 99);
  CHECK(scc.volume(4) == 15);
  CHECK(scc.enables() == 0x10);
}

TEST_CASE("SCC+ channel period and volume produce its configured level", "[scc]") {
  Scc scc;
  StereoSynth synth;
  synth.set_rates(3'579'545.0, 48000.0);
  scc.reset();
  scc.set_scc_plus(true);
  for (std::uint8_t i = 0; i < 32; ++i) {
    scc.write(static_cast<std::uint8_t>(0x80 + i), 64, synth, 0); // channel 5's own wavetable, all 64
  }
  scc.write(0xA8, 99, synth, 0); // channel 5 low period byte
  scc.write(0xA9, 0, synth, 0);
  scc.write(0xAE, 15, synth, 0);
  scc.write(0xAF, 0x10, synth, 0);
  CHECK(scc.period(4) == 99);
  CHECK(scc.volume(4) == 15);
  scc.update(synth, 100);
  CHECK(scc.level() != 0);
}

TEST_CASE("SCC plain channel 4 write also writes channel 5 until SCC+ mode", "[scc]") {
  Scc scc;
  StereoSynth synth;
  synth.set_rates(3'579'545.0, 48000.0);
  scc.reset();
  scc.write(0x60, 0x23, synth, 0);
  scc.set_scc_plus(true);
  CHECK(scc.read(0x60) == 0x23);
  CHECK(scc.read(0x80) == 0x23);
  scc.write(0x80, 0x45, synth, 0);
  CHECK(scc.read(0x80) == 0x45);
  CHECK(scc.read(0x60) == 0x23);
}
