// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/vrc7/vrc7.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdlib>

using vitrine::devices::StereoSynth;
using vitrine::devices::Vrc7;

TEST_CASE("VRC7: an instrument of its own sounds", "[vrc7]") {
  constexpr int kClock = 1'789'773;
  constexpr int kFrame = 29'780;
  Vrc7 chip;
  StereoSynth synth;
  synth.set_rates(kClock, 44'100);
  const auto loudest = [&] {
    int most = 0;
    for (int frame = 0; frame < 10; ++frame) {
      chip.end_frame(kFrame, synth);
      for (const std::int16_t sample : synth.end_frame(kFrame)) {
        most = std::max(most, std::abs(static_cast<int>(sample)));
      }
    }
    return most;
  };
  CHECK(loudest() == 0);
  const auto put = [&](std::uint8_t reg, std::uint8_t value) {
    chip.write_address(reg);
    chip.write_data(value);
  };
  put(0x30, 0x10);
  put(0x10, 0x80);
  put(0x20, 0x19);
  CHECK(loudest() > 100);
}
