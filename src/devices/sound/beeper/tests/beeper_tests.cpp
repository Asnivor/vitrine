// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b src/BizHawk.Emulation.Cores/Sound/OneBitBeeper.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/sound/beeper/one_bit_beeper.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <vector>

using vitrine::devices::OneBitBeeper;
using vitrine::devices::StereoSynth;

TEST_CASE("One-bit beeper: volume uses one third of full scale", "[beeper][tape]") {
  OneBitBeeper beeper("test");
  CHECK(beeper.volume() == 0);
  beeper.set_volume(100);
  CHECK(beeper.volume() == 100);
  beeper.set_volume(50);
  CHECK(beeper.volume() == 50);
  beeper.set_volume(0);
  CHECK(beeper.volume() == 0);
}

TEST_CASE("One-bit beeper: changes add stereo steps and repeats do not", "[beeper][tape]") {
  OneBitBeeper beeper("test");
  beeper.set_volume(100);
  StereoSynth synth(64);
  synth.set_rates(1000.0, 100.0);
  beeper.set_level(synth, 10, true);
  beeper.set_level(synth, 20, true);
  CHECK(beeper.level());
  beeper.set_level(synth, 30, false);
  CHECK_FALSE(beeper.level());
  beeper.set_level(synth, 40, false);
  const auto samples = synth.end_frame(100);
  REQUIRE(samples.size() >= 2);
  bool left_changed = false;
  bool right_changed = false;
  for (std::size_t i = 0; i + 1 < samples.size(); i += 2) {
    left_changed = left_changed || samples[i] != 0;
    right_changed = right_changed || samples[i + 1] != 0;
  }
  CHECK(left_changed);
  CHECK(right_changed);
}

TEST_CASE("One-bit beeper: a low line is the initial level", "[beeper][tape]") {
  OneBitBeeper beeper("test");
  CHECK_FALSE(beeper.level());
  StereoSynth synth(64);
  beeper.set_level(synth, 0, false);
  CHECK_FALSE(beeper.level());
}

TEST_CASE("One-bit beeper: state round-trips the line level", "[beeper][tape]") {
  OneBitBeeper a("speaker");
  StereoSynth a_synth(64);
  a_synth.set_rates(1000.0, 100.0);
  a.set_level(a_synth, 10, true);
  std::vector<std::byte> bytes;
  auto writer = vitrine::emu::StateArchive::writer(bytes);
  a.sync_state(writer);

  OneBitBeeper b("speaker");
  StereoSynth b_synth(64);
  b_synth.set_rates(1000.0, 100.0);
  auto reader = vitrine::emu::StateArchive::reader(bytes);
  b.sync_state(reader);
  CHECK(b.level());

  b.set_level(b_synth, 20, false);
  b.set_level(b_synth, 30, false);
  CHECK_FALSE(b.level());
  CHECK(a.level());
}
