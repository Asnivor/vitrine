// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/ymopn/ymopn.h"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("YM2203 SSG input and timer A survive a state round trip", "[pc88][ymopn]") {
  vitrine::devices::StereoSynth synth;
  synth.set_rates(4'000'000, 48000);
  vitrine::devices::YmOpn chip;
  chip.inputs(0xFE, 0x7F);
  chip.write(0, 14);
  CHECK(chip.read(1) == 0xFE);
  const auto reg = [&](int index, int data) {
    chip.write(0, static_cast<std::uint8_t>(index));
    chip.write(1, static_cast<std::uint8_t>(data));
  };
  reg(0x24, 255);
  reg(0x25, 3);
  reg(0x27, 5);
  CHECK((chip.read(0) & 128) != 0);
  const int expiry = chip.next_event();
  REQUIRE(expiry == 72);
  chip.run_to(expiry - 1, synth);
  CHECK_FALSE(chip.interrupt());
  std::vector<std::byte> bytes;
  auto writer = vitrine::emu::StateArchive::writer(bytes);
  chip.sync_state(writer);
  chip.run_to(expiry, synth);
  CHECK(chip.interrupt());
  reg(0x27, 16);
  CHECK_FALSE(chip.interrupt());
  auto reader = vitrine::emu::StateArchive::reader(bytes);
  chip.sync_state(reader);
  chip.run_to(expiry, synth);
  CHECK((chip.read(0) & 1) != 0);
  CHECK(chip.interrupt());
}
