// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/sn76477/sn76477.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <vector>

namespace {

// A VCO-only sound like the Hector can make: the VCO on the internal SLF supply, the output
// enabled and the mixer at O (VCO).
void setup_vco(vitrine::devices::Sn76477& chip) {
  chip.reset();
  chip.enable_w(0);
  chip.mixer_a_w(0);
  chip.mixer_b_w(0);
  chip.mixer_c_w(0);
  chip.vco_w(0);
  chip.vco_res_w(203548.0);
  chip.vco_cap_w(47e-9);
  chip.vco_voltage_w(1.41);
  chip.pitch_voltage_w(1.41);
  chip.attack_res_w(32054.0);
  chip.decay_res_w(252325.0);
  chip.attack_decay_cap_w(0.47e-6);
  chip.amplitude_res_w(128.0);
  chip.feedback_res_w(100000.0);
  chip.envelope_1_w(0);
  chip.envelope_2_w(0);
  chip.slf_cap_w(0.1e-6);
  chip.slf_res_w(37268.0);
  chip.one_shot_res_w(1000e3);
  chip.one_shot_cap_w(1.0e-6);
  chip.noise_filter_res_w(1760.0);
  chip.noise_filter_cap_w(0.39e-6);
  chip.noise_clock_res_w(47000.0);
}

} // namespace

TEST_CASE("SN76477 VCO produces sound when enabled and silence when inhibited", "[sn76477]") {
  using vitrine::devices::Sn76477;
  Sn76477 chip(48000);
  setup_vco(chip);
  std::vector<std::int16_t> samples(9600);
  chip.generate(samples.data(), static_cast<int>(samples.size()));
  const auto [low, high] = std::minmax_element(samples.begin() + 4800, samples.end());
  CHECK((*high - *low) > 1000);

  Sn76477 muted(48000);
  setup_vco(muted);
  muted.enable_w(1); // pin 9 high: inhibited, output at the centre
  std::array<std::int16_t, 4800> quiet{};
  muted.generate(quiet.data(), static_cast<int>(quiet.size()));
  for (const auto sample : quiet) {
    CHECK(sample == 0);
  }
}

TEST_CASE("SN76477 state round trip continues the same signal", "[sn76477]") {
  using vitrine::devices::Sn76477;
  Sn76477 chip(48000);
  setup_vco(chip);
  std::array<std::int16_t, 1200> before{};
  chip.generate(before.data(), static_cast<int>(before.size()));
  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  chip.sync_state(writer);
  std::array<std::int16_t, 1200> expected{};
  chip.generate(expected.data(), static_cast<int>(expected.size()));

  Sn76477 restored(48000);
  auto reader = vitrine::emu::StateArchive::reader(state);
  restored.sync_state(reader);
  std::array<std::int16_t, 1200> actual{};
  restored.generate(actual.data(), static_cast<int>(actual.size()));
  CHECK(actual == expected);
}

TEST_CASE("SN76477 reset starts at the centre output level", "[sn76477]") {
  vitrine::devices::Sn76477 chip(48000);
  chip.reset();
  std::array<std::int16_t, 4800> samples{};
  chip.generate(samples.data(), static_cast<int>(samples.size()));
  for (const auto sample : samples) {
    // The power-on pin and component values select no resistor or capacitor source.
    CHECK(sample == 0);
  }
}
