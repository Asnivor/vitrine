// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "devices/sound/huc6280_psg/huc6280_psg.h"
#include "devices/sound/synth/band_limited_synth.h"

#include <catch2/catch_test_macros.hpp>

namespace {
using namespace vitrine::devices;

TEST_CASE("HuC6280 PSG stereo DDA and 1.5 dB levels", "[pcengine][huc6280_psg]") {
  StereoSynth synth;
  synth.set_rates(21477270, 48000);
  HuC6280Psg sound;
  sound.write(1, 255, synth);
  for (std::uint8_t i = 0; i < 6; ++i) {
    sound.write(0, i, synth);
    sound.write(5, 0xf0, synth);
    sound.write(4, 0xdf, synth);
    sound.write(6, 31, synth);
    CHECK(sound.channels_[i].left == 2880);
    CHECK(sound.channels_[i].right == 0);
    sound.write(4, 0xde, synth);
    CHECK(sound.channels_[i].left == 2423);
    sound.write(4, 0xc0, synth);
    CHECK(sound.channels_[i].left == 0);
  }
}

TEST_CASE("HuC6280 PSG: of a wave above hearing only the average is heard, and it turns as it did",
          "[pcengine][huc6280_psg]") {
  StereoSynth synth;
  synth.set_rates(21477270, 48000);
  HuC6280Psg sound;
  sound.write(1, 0xFF, synth);
  sound.write(0, 2, synth);
  sound.write(5, 0xF0, synth);
  for (std::uint8_t j = 0; j < 32; ++j) {
    sound.write(6, j < 24 ? 31 : 0, synth);
  }
  sound.write(2, 1, synth);
  sound.write(4, 0x9F, synth);
  const auto& channel = sound.channels_[2];
  const int average = channel.left;
  CHECK(average == (24 * 2880 - 8 * 3072) / 32);
  sound.run_to(5, synth);
  CHECK(channel.position == 0);
  sound.run_to(6, synth);
  CHECK(channel.position == 1);
  sound.run_to(6 * 27 + 1, synth);
  CHECK(channel.position == 27);
  CHECK(channel.sample == 0);
  CHECK(channel.remaining == 5);
  CHECK(channel.left == average);
  sound.write(2, 4, synth); // low enough to be put out as it is
  CHECK(channel.left == -3072);
}

TEST_CASE("HuC6280 PSG wave, modulation and noise periods", "[pcengine][huc6280_psg]") {
  StereoSynth synth;
  synth.set_rates(21477270, 48000);
  HuC6280Psg sound;
  for (std::uint8_t i = 0; i < 2; ++i) {
    sound.write(0, i, synth);
    sound.write(2, 4, synth);
    for (std::uint8_t j = 0; j < 32; ++j) {
      sound.write(6, j, synth);
    }
    sound.write(4, 0x9f, synth);
  }
  sound.run_to(23, synth);
  CHECK(sound.channels_[0].sample == 0);
  sound.run_to(24, synth);
  CHECK(sound.channels_[0].sample == 1);
  sound.write(8, 3, synth);
  sound.write(9, 0x81, synth);
  CHECK(sound.channels_[1].sample == 0);
  CHECK(sound.channels_[1].remaining == 0);
  sound.write(9, 1, synth);
  CHECK(sound.channels_[1].remaining == 72);
  CHECK(sound.channels_[0].remaining == 4084 * 6);
  sound.write(7, 0x9e, synth);
  CHECK(sound.channels_[1].noise == 0);
  sound.write(0, 4, synth);
  sound.write(4, 0x9f, synth);
  sound.write(7, 0x9e, synth);
  sound.run_to(407, synth);
  CHECK(sound.channels_[4].shift == 1);
  sound.run_to(408, synth);
  CHECK(sound.channels_[4].shift == 0x20000);
}
} // namespace
