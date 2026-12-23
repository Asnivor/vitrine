// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/msm5205/msm5205.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <vector>

using vitrine::devices::Msm5205;

TEST_CASE("MSM5205: the pins choose the rate", "[msm5205]") {
  Msm5205 chip;
  chip.set_mode(4);
  CHECK(chip.sample_clocks() == 96);
  chip.set_mode(5);
  CHECK(chip.sample_clocks() == 48);
  chip.set_mode(6);
  CHECK(chip.sample_clocks() == 64);
  chip.set_mode(7);
  CHECK(chip.sample_clocks() == 0);
}

TEST_CASE("MSM5205: values move the signal by the step, and the step by themselves", "[msm5205]") {
  Msm5205 chip;
  chip.set_reset(false);
  chip.write_data(0x7);
  CHECK(chip.sample() == 28); // 16 + 8 + 4 + 2 = 30, without the lowest two bits
  CHECK(chip.sample() == 92); // the step is 34 now: 34 + 17 + 8 + 4 more
  chip.write_data(0x8);
  CHECK(chip.sample() == 84); // the step is 73: down by an eighth
  for (int i = 0; i < 100; ++i) {
    chip.write_data(0x7);
    (void)chip.sample();
  }
  CHECK(chip.level() == 2044);
  chip.set_reset(true);
  CHECK(chip.sample() == 0);
}

TEST_CASE("MSM5205: three bits are the upper three", "[msm5205]") {
  Msm5205 three;
  Msm5205 four;
  three.set_mode(1);
  for (Msm5205* chip : {&three, &four}) {
    chip->set_reset(false);
  }
  for (int i = 0; i < 50; ++i) {
    const auto value = static_cast<std::uint8_t>(i * 5 % 8);
    three.write_data(value);
    four.write_data(static_cast<std::uint8_t>(value << 1));
    CHECK(three.sample() == four.sample());
  }
}

TEST_CASE("MSM5205: a state comes back as it was", "[msm5205]") {
  Msm5205 chip;
  chip.set_reset(false);
  chip.write_data(0x5);
  (void)chip.sample();
  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  chip.sync_state(writer);
  Msm5205 other;
  auto reader = vitrine::emu::StateArchive::reader(saved);
  other.sync_state(reader);
  CHECK(other.level() == chip.level());
  CHECK(other.sample() == chip.sample());
}
