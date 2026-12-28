// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/ymz263/ymz263.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <cstdlib>

using vitrine::devices::Ymz263;

namespace {

constexpr std::uint8_t kControl = 9, kVolume = 10, kData = 11, kFormat = 12, kMidiControl = 13, kMidiData = 14;

void set(Ymz263& chip, std::uint8_t index, std::uint8_t value, std::size_t channel = 0) {
  chip.select(index);
  chip.write(channel, value);
}
void step(Ymz263& chip, int ticks) {
  for (int tick = 0; tick < ticks; ++tick)
    chip.step();
}

} // namespace

TEST_CASE("YMZ263: samples come from the queue, which asks for more", "[ymz263]") {
  Ymz263 chip;
  set(chip, kFormat, 0x14); // 8 bits, a report below 32 bytes
  set(chip, kVolume, 0xFF);
  chip.select(kData);
  for (int index = 0; index < 40; ++index)
    chip.write(0, static_cast<std::uint8_t>(index));
  set(chip, kControl, 0x27); // to the left, 44.1 kHz
  step(chip, 12 * 8);
  CHECK(chip.left() == 7 * 256);
  CHECK(chip.right() == 0);
  CHECK_FALSE(chip.interrupt()); // 32 are left
  step(chip, 12);
  CHECK(chip.interrupt());
  CHECK(chip.read_status() == 0x01);
  CHECK_FALSE(chip.interrupt());
  step(chip, 12);
  CHECK(chip.interrupt()); // again, as nothing has come
  set(chip, kFormat, 0x16);
  CHECK_FALSE(chip.interrupt()); // held back
  set(chip, kControl, 0x80);
  CHECK(chip.left() == 0);
}

TEST_CASE("YMZ263: twelve bits in either order", "[ymz263]") {
  Ymz263 chip;
  set(chip, kFormat, 0x20);
  chip.select(kData);
  chip.write(0, 0x34);
  chip.write(0, 0xF2);
  set(chip, kControl, 0x27);
  step(chip, 12);
  CHECK(chip.left() == 0x234 * 16);
  set(chip, kControl, 0x80);
  set(chip, kFormat, 0x40);
  chip.select(kData);
  chip.write(0, 0x40);
  chip.write(0, 0x23);
  set(chip, kControl, 0x27);
  step(chip, 12);
  CHECK(chip.left() == 0x234 * 16);
}

TEST_CASE("YMZ263: what one channel records in ADPCM the other plays", "[ymz263]") {
  constexpr int kLoud = 8000;
  Ymz263 chip;
  set(chip, kFormat, 0x02);
  set(chip, kFormat, 0x02, 1);
  set(chip, kControl, 0x01); // records at 22 kHz
  for (int sample = 0; sample < 200; ++sample) {
    chip.set_input(sample % 100 < 50 ? kLoud : -kLoud);
    step(chip, 24);
  }
  chip.select(kData);
  for (int index = 0; index < 100; ++index)
    chip.write(1, chip.read(0));
  set(chip, kControl, 0x43, 1);
  step(chip, 24 * 48);
  CHECK(std::abs(chip.right() - kLoud) < kLoud / 8);
  step(chip, 24 * 50);
  CHECK(std::abs(chip.right() + kLoud) < kLoud / 8);
}

TEST_CASE("YMZ263: a timer reports in time", "[ymz263]") {
  Ymz263 chip;
  set(chip, 2, 100);
  set(chip, 8, 0x61);
  step(chip, 99);
  CHECK_FALSE(chip.interrupt());
  step(chip, 1);
  CHECK(chip.interrupt());
  CHECK(chip.read_status() == 0x10);
  set(chip, 4, 10); // timer 2 counts the base counter's rounds
  set(chip, 6, 3);
  set(chip, 8, 0x3C);
  step(chip, 29);
  CHECK_FALSE(chip.interrupt());
  step(chip, 1);
  CHECK(chip.read_status() == 0x40);
}

TEST_CASE("YMZ263: MIDI goes out at its speed, and comes in", "[ymz263]") {
  Ymz263 chip;
  std::uint8_t value = 0;
  set(chip, kMidiControl, 0x31); // sending may interrupt
  CHECK(chip.interrupt());
  set(chip, kMidiData, 0x90);
  set(chip, kMidiData, 0x40);
  CHECK_FALSE(chip.interrupt());
  step(chip, 1);
  REQUIRE(chip.take_sent(value));
  CHECK(value == 0x90);
  step(chip, 168);
  CHECK_FALSE(chip.take_sent(value));
  step(chip, 1);
  REQUIRE(chip.take_sent(value));
  CHECK(value == 0x40);
  CHECK(chip.interrupt());
  CHECK((chip.read_status() & 0x08) != 0); // with nothing more to send, that's the end of it
  CHECK_FALSE(chip.interrupt());
  CHECK((chip.read_status() & 0x08) != 0);
  set(chip, kMidiData, 0x7F);
  step(chip, 170);
  CHECK(chip.interrupt());
  set(chip, kMidiControl, 0x3C); // receiving
  CHECK_FALSE(chip.interrupt());
  chip.receive(0x80);
  CHECK(chip.interrupt());
  chip.select(kMidiData);
  CHECK(chip.read(0) == 0x80);
  CHECK_FALSE(chip.interrupt());
}
