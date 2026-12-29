// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/qsound/qsound.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

using vitrine::devices::QSound;

namespace {

// Tables of our own: the unfiltered part at full strength on the left and at half on the right, and no filtered part.
std::vector<std::uint8_t> rom() {
  std::vector<std::uint8_t> bytes(QSound::kRomSize);
  for (std::size_t place = 0; place < 98; ++place) {
    bytes[(0x110 + place) * 2 + 1] = 0xC0; // -4000h
    bytes[(0x110 + 196 + place) * 2 + 1] = 0xE0;
  }
  return bytes;
}

void write(QSound& chip, std::uint8_t number, unsigned value) {
  chip.write(0, static_cast<std::uint8_t>(value >> 8));
  chip.write(1, static_cast<std::uint8_t>(value & 0xFF));
  chip.write(2, number);
}

void run(QSound& chip, int samples) {
  for (int i = 0; i < samples; ++i) {
    chip.run_sample();
  }
}

} // namespace

TEST_CASE("QSound: it is busy at first, and for a moment after each register", "[qsound]") {
  QSound chip;
  CHECK(chip.status() == 0);
  run(chip, 4);
  CHECK(chip.status() == 0);
  run(chip, 1);
  CHECK(chip.status() == 0x80);
  write(chip, 0x80, 0x120);
  CHECK(chip.status() == 0);
  run(chip, 1);
  CHECK(chip.status() == 0x80);
}

TEST_CASE("QSound: a voice plays its sample over and over, late by the delay", "[qsound]") {
  const auto tables = rom();
  std::vector<std::uint8_t> samples(0x20000);
  for (std::size_t at = 0x10100; at < 0x10110; ++at) {
    samples[at] = at < 0x10108 ? 0x40 : 0xC0;
  }
  QSound chip;
  chip.set_rom(tables);
  chip.set_samples(samples);
  run(chip, 5);
  write(chip, 0x08, 0x8001); // the bank of voice 2 is among voice 1's registers
  write(chip, 0x11, 0x0100); // from here
  write(chip, 0x12, 0x1000); // a sample a sample
  write(chip, 0x14, 0x0010); // the loop
  write(chip, 0x15, 0x0110); // the end
  write(chip, 0x16, 0x4000); // as loud as it is
  int highs = 0;
  int lows = 0;
  int highs_right = 0;
  run(chip, 60);
  for (int i = 0; i < 160; ++i) {
    chip.run_sample();
    highs += chip.left() > 16000 && chip.left() <= 16384 ? 1 : 0;
    highs_right += chip.right() > 8000 && chip.right() <= 8192 ? 1 : 0;
    lows += chip.left() < -16000 && chip.left() >= -16384 ? 1 : 0;
  }
  CHECK(highs == 80);
  CHECK(lows == 80);
  CHECK(highs_right == 80);
}

TEST_CASE("QSound: without its ROM it is silent, and a state comes back as it was", "[qsound]") {
  const auto tables = rom();
  const std::vector<std::uint8_t> samples(0x100, 0x20);
  QSound chip;
  chip.set_samples(samples);
  run(chip, 5);
  write(chip, 0x00, 0x8000); // voice 1's bank
  write(chip, 0x0A, 0x0400);
  write(chip, 0x0D, 0x0100);
  write(chip, 0x0E, 0x4000);
  run(chip, 100);
  CHECK(chip.left() == 0);
  chip.set_rom(tables);
  run(chip, 60);
  CHECK(chip.left() > 8000);

  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  chip.sync_state(writer);
  QSound other;
  other.set_rom(tables);
  other.set_samples(samples);
  auto reader = vitrine::emu::StateArchive::reader(saved);
  other.sync_state(reader);
  for (int i = 0; i < 1000; ++i) {
    chip.run_sample();
    other.run_sample();
    CHECK(chip.left() == other.left());
  }
}
