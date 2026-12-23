// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/ymopl/ymopl.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <utility>

namespace vitrine::devices {
namespace {

constexpr int kClock = 3'579'545;

int peak(YmOpl& chip, StereoSynth& synth, int frames) {
  int most = 0;
  for (int frame = 0; frame < frames; ++frame) {
    chip.run_to(kClock / 60, synth);
    chip.end_frame(kClock / 60);
    for (const std::int16_t sample : synth.end_frame(kClock / 60)) {
      most = std::max(most, std::abs(int{sample}));
    }
  }
  return most;
}

} // namespace

TEST_CASE("OPL: its timers are how a program finds it", "[ymopl]") {
  for (const YmOpl::Kind kind : {YmOpl::Kind::kOpl2, YmOpl::Kind::kOpl3}) {
    YmOpl chip(kind, kind == YmOpl::Kind::kOpl2 ? 1 : 4);
    StereoSynth synth{8192};
    synth.set_rates(kClock, 48'000);
    const auto write = [&](int index, int value) {
      chip.write(0, static_cast<std::uint8_t>(index));
      chip.write(1, static_cast<std::uint8_t>(value));
    };
    write(4, 0x60);
    write(4, 0x80);
    CHECK((chip.read(0) & 0xE0) == 0);
    write(2, 0xFF);
    write(4, 0x21);
    chip.run_to(kClock / 10'000, synth); // the first timer counts 80 us
    CHECK((chip.read(0) & 0xE0) == 0xC0);
    CHECK((chip.read(0) & 0x06) == (kind == YmOpl::Kind::kOpl2 ? 6 : 0));
  }
}

TEST_CASE("OPL: a note sounds, and stops", "[ymopl]") {
  YmOpl chip(YmOpl::Kind::kOpl2, 1);
  StereoSynth synth{8192};
  synth.set_rates(kClock, 48'000);
  const auto write = [&](int index, int value) {
    chip.write(0, static_cast<std::uint8_t>(index));
    chip.write(1, static_cast<std::uint8_t>(value));
  };
  CHECK(peak(chip, synth, 4) == 0);
  for (const auto& [index, value] : {std::pair{0x20, 1}, std::pair{0x23, 1}, std::pair{0x40, 0x10}, std::pair{0x43, 0},
                                     std::pair{0x60, 0xF0}, std::pair{0x63, 0xF0}, std::pair{0x80, 0x77},
                                     std::pair{0x83, 0x77}, std::pair{0xA0, 0x98}, std::pair{0xB0, 0x31}}) {
    write(index, value);
  }
  CHECK(peak(chip, synth, 10) > 1000);
  write(0xB0, 0x11);
  (void)peak(chip, synth, 60);
  CHECK(peak(chip, synth, 10) < 100);
}

} // namespace vitrine::devices
