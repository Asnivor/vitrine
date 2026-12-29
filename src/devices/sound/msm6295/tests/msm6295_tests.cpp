// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/msm6295/msm6295.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

using vitrine::devices::Msm6295;

namespace {

// Phrase 1 is four bytes at 400h, phrase 2 one byte after them; phrase 3 ends before it starts.
std::vector<std::uint8_t> rom() {
  std::vector<std::uint8_t> bytes(0x500);
  const auto phrase = [&](std::size_t number, std::size_t first, std::size_t last) {
    bytes[number * 8 + 1] = static_cast<std::uint8_t>(first >> 8);
    bytes[number * 8 + 2] = static_cast<std::uint8_t>(first & 0xFF);
    bytes[number * 8 + 4] = static_cast<std::uint8_t>(last >> 8);
    bytes[number * 8 + 5] = static_cast<std::uint8_t>(last & 0xFF);
  };
  phrase(1, 0x400, 0x403);
  phrase(2, 0x404, 0x405);
  phrase(3, 0x405, 0x404);
  bytes[0x400] = 0x78;
  bytes[0x404] = 0x70;
  return bytes;
}

} // namespace

TEST_CASE("MSM6295: a phrase is its bytes, the upper half first", "[msm6295]") {
  const auto bytes = rom();
  Msm6295 chip;
  chip.set_samples(bytes);
  CHECK(chip.status() == 0xF0);
  chip.write(0x81);
  CHECK(chip.status() == 0xF0); // not before the second byte
  chip.write(0x20);
  CHECK(chip.status() == 0xF2);
  CHECK(chip.sample() == 30); // 16 + 8 + 4 + 2
  CHECK(chip.sample() == 26); // the step is 34 now: down by an eighth
  for (int i = 0; i < 6; ++i) {
    CHECK(chip.status() == 0xF2);
    (void)chip.sample();
  }
  CHECK(chip.status() == 0xF0);
  CHECK(chip.sample() == 0);
}

TEST_CASE("MSM6295: voices are added, made softer and stopped", "[msm6295]") {
  const auto bytes = rom();
  Msm6295 chip;
  chip.set_samples(bytes);
  chip.write(0x81);
  chip.write(0x10);
  chip.write(0x82);
  chip.write(0x82); // on voice 3, 6 decibels down
  CHECK(chip.status() == 0xF9);
  CHECK(chip.sample() == 30 + 15);
  chip.write(0x81);
  chip.write(0x10);                // plays already
  CHECK(chip.sample() == 26 + 17); // the second one goes up by an eighth of 34, to 34
  chip.write(0x08);
  CHECK(chip.status() == 0xF8);
  chip.write(0x83);
  chip.write(0x10);
  CHECK(chip.status() == 0xF8); // nothing to play
}

TEST_CASE("MSM6295: the pin chooses the rate, and a state comes back as it was", "[msm6295]") {
  const auto bytes = rom();
  Msm6295 chip;
  chip.set_samples(bytes);
  CHECK(chip.sample_clocks() == 132);
  chip.set_fast(false);
  CHECK(chip.sample_clocks() == 165);
  chip.write(0x81);
  chip.write(0x10);
  (void)chip.sample();
  chip.write(0x82);

  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  chip.sync_state(writer);
  Msm6295 other;
  other.set_samples(bytes);
  auto reader = vitrine::emu::StateArchive::reader(saved);
  other.sync_state(reader);
  CHECK(other.sample_clocks() == 165);
  chip.write(0x40);
  other.write(0x40);
  CHECK(other.status() == chip.status());
  CHECK(other.sample() == chip.sample());
}
