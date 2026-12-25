// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/asc/asc.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

namespace vitrine::devices {
namespace {

constexpr int kFifoB = 0x400;
constexpr int kMode = 0x801;
constexpr int kControl = 0x802;
constexpr int kFifoMode = 0x803;
constexpr int kStatus = 0x804;
constexpr int kVolume = 0x806;

void fill(AppleSoundChip& chip, int address, int count, std::uint8_t value) {
  for (int i = 0; i < count; ++i) {
    chip.write(address, value);
  }
}

} // namespace

TEST_CASE("The Apple Sound Chip plays its FIFOs and tells when they are half empty", "[asc][mac]") {
  AppleSoundChip chip(AppleSoundChip::Model::kAsc);
  chip.write(kMode, 1);
  chip.write(kControl, 2); // stereo
  fill(chip, 0, 0x280, 0x90);
  fill(chip, kFifoB, 0x280, 0x70);
  CHECK_FALSE(chip.interrupt());
  chip.tick();
  CHECK(chip.levels().left == 0x10);
  CHECK(chip.levels().right == -0x10);
  for (int i = 0; i < 0x80; ++i) {
    CHECK_FALSE(chip.interrupt());
    chip.tick();
  }
  chip.tick();
  CHECK(chip.interrupt());
  CHECK(chip.read(kStatus) == 0x05);
  CHECK(chip.read(kStatus) == 0);
  CHECK_FALSE(chip.interrupt());
}

TEST_CASE("The Apple Sound Chip stays at its last level once a FIFO is empty", "[asc][mac]") {
  AppleSoundChip chip(GENERATE(AppleSoundChip::Model::kAsc, AppleSoundChip::Model::kV8));
  chip.write(kMode, 1);
  fill(chip, 0, 3, 0x90);
  for (int i = 0; i < 10; ++i) {
    chip.tick();
    CHECK(chip.levels().left == 0x10);
    CHECK(chip.levels().right == 0x10);
  }
}

TEST_CASE("The Apple Sound Chip's FIFO fills, and is emptied by its mode register", "[asc][mac]") {
  AppleSoundChip chip(AppleSoundChip::Model::kAsc);
  chip.write(kMode, 1);
  fill(chip, 0, 0x3fe, 0xff);
  CHECK_FALSE(chip.interrupt());
  chip.write(0, 0xff);
  CHECK(chip.interrupt());
  CHECK(chip.read(kStatus) == 0x02);
  chip.write(kFifoMode, 0x80);
  CHECK(chip.read(kStatus) == 0x0a);
  chip.write(kStatus, 0x05); // flags written back interrupt again
  CHECK(chip.interrupt());
}

TEST_CASE("The Apple Sound Chip mixes four waveforms, each at its own rate", "[asc][mac]") {
  AppleSoundChip chip(AppleSoundChip::Model::kAsc);
  for (int i = 0; i < 0x800; ++i) {
    chip.write(i, 0x80);
  }
  // voice 1 is bank A's second half: a step at its middle
  for (int i = 0x300; i < 0x400; ++i) {
    chip.write(i, 0xc0);
  }
  chip.write(kMode, 2);
  chip.write(0x81d, 0x40); // its increment: 128 samples a tick
  CHECK(chip.read(0x81d) == 0x40);
  chip.tick();
  CHECK(chip.levels().left == 0);
  chip.tick();
  CHECK(chip.levels().left == 0x40);
  CHECK(chip.read(0x819) == 0x80);
  chip.tick();
  CHECK(chip.levels().left == 0x40);
  chip.tick();
  CHECK(chip.levels().left == 0);
}

TEST_CASE("The V8's sound chip has one queue, and interrupts while it is below half", "[asc][mac]") {
  AppleSoundChip chip(AppleSoundChip::Model::kV8);
  CHECK(chip.read(0x800) == 0xe8);
  CHECK(chip.read(kMode) == 1);
  chip.tick();
  CHECK(chip.interrupt());
  CHECK(chip.read(kStatus) == 0x03);
  CHECK(chip.interrupt()); // reading doesn't quiet it
  fill(chip, 0, 0x201, 0x81);
  CHECK_FALSE(chip.interrupt());
  CHECK(chip.read(kStatus) == 0);
  chip.write(kVolume, 0xe0);
  CHECK(chip.volume() == 7);
}

} // namespace vitrine::devices
