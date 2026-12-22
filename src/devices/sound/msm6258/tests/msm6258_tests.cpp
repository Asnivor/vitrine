// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/msm6258/msm6258.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <limits>
#include <vector>

using vitrine::devices::Msm6258;
using vitrine::devices::StereoSynth;

namespace {

constexpr int kClock = 4'000'000;
constexpr int kPeriod = 256; // 8 MHz / 512, in 4 MHz clocks

} // namespace

TEST_CASE("MSM6258 asks for a byte every second sample", "[x68000][msm6258]") {
  StereoSynth synth;
  synth.set_rates(kClock, 48000);
  Msm6258 chip;
  chip.reset();
  chip.set_period(kPeriod);
  CHECK(chip.status() == 0xC0);
  CHECK(chip.next_event() == std::numeric_limits<std::int64_t>::max());
  chip.write_control(2);
  CHECK(chip.status() == 0x40);
  CHECK(chip.data_request());
  chip.write_data(0x77);
  CHECK_FALSE(chip.data_request());
  chip.run_to(kPeriod - 1, synth, 0);
  CHECK_FALSE(chip.data_request());
  chip.run_to(kPeriod, synth, 0);
  CHECK(chip.data_request());
  chip.write_data(0x77);
  chip.run_to(kPeriod * 3 - 1, synth, 0);
  CHECK_FALSE(chip.data_request());
  chip.run_to(kPeriod * 3, synth, 0);
  CHECK(chip.data_request());
  chip.write_control(1);
  CHECK_FALSE(chip.data_request());
  CHECK(chip.status() == 0xC0);
}

TEST_CASE("MSM6258 decodes to the 12-bit range on the panned channel", "[x68000][msm6258]") {
  StereoSynth synth(8192);
  synth.set_rates(kClock, 48000);
  Msm6258 chip;
  chip.reset();
  chip.set_period(kPeriod);
  chip.set_output(false, true, 256);
  chip.write_control(2);
  chip.write_data(0x77);
  chip.run_to(kPeriod * 60, synth, 0);
  const auto samples = synth.end_frame(kPeriod * 60);
  int left = 0;
  int right = 0;
  for (std::size_t i = 0; i < samples.size(); i += 2) {
    left = std::max(left, std::abs(static_cast<int>(samples[i])));
    right = std::max(right, static_cast<int>(samples[i + 1]));
  }
  CHECK(left == 0);
  // 2044 x 16, less the coupling capacitor's droop.
  CHECK(right > 29000);
}

TEST_CASE("MSM6258 restores mid-byte", "[x68000][msm6258]") {
  StereoSynth synth;
  synth.set_rates(kClock, 48000);
  Msm6258 chip;
  chip.reset();
  chip.set_period(kPeriod);
  chip.write_control(2);
  chip.write_data(0x35);
  chip.run_to(kPeriod, synth, 0);
  std::vector<std::byte> bytes;
  auto writer = vitrine::emu::StateArchive::writer(bytes);
  chip.sync_state(writer);
  Msm6258 other;
  auto reader = vitrine::emu::StateArchive::reader(bytes);
  other.sync_state(reader);
  chip.write_data(0xA4);
  other.write_data(0xA4);
  chip.run_to(kPeriod * 9, synth, 0);
  other.run_to(kPeriod * 9, synth, 0);
  std::vector<std::byte> first;
  std::vector<std::byte> second;
  auto first_writer = vitrine::emu::StateArchive::writer(first);
  auto second_writer = vitrine::emu::StateArchive::writer(second);
  chip.sync_state(first_writer);
  other.sync_state(second_writer);
  CHECK(first == second);
}
