// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/easc/easc.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <cstddef>

using vitrine::devices::EnhancedSoundChip;

namespace {

constexpr int kRight = 0x400;
constexpr int kVersion = 0x800;
constexpr int kMode = 0x801;
constexpr int kFifoMode = 0x803;
constexpr int kStatus = 0x804;
constexpr int kVolume = 0x806;
constexpr int kRateHigh = 0xf04;
constexpr int kRateLow = 0xf05;
constexpr int kFormat = 0xf08;
constexpr int kInterruptOff = 0xf09;
constexpr int kFilters = 0xf10;
constexpr int kSecond = 0x20;

struct Rig {
  EnhancedSoundChip chip;
  Rig() {
    chip.write(kMode, 1);
    chip.write(kFifoMode, 0x80);
    chip.write(kFifoMode, 0);
  }
  void fill(int fifo, int count, int value) {
    for (int i = 0; i < count; ++i) {
      chip.write(fifo, static_cast<std::uint8_t>(value));
    }
  }
};

} // namespace

TEST_CASE("Enhanced Sound Chip: the two FIFOs play side by side", "[easc]") {
  Rig rig;
  EnhancedSoundChip& chip = rig.chip;
  CHECK(chip.read(kVersion) == 0xb0);
  chip.write(kVolume, 0xa0);
  CHECK(chip.volume() == 5);
  chip.write(0, 0x80);
  chip.write(0, 0xff);
  chip.write(kRight, 0x00);
  chip.write(kRight, 0x81);
  chip.tick();
  CHECK(chip.levels().left == 0);
  CHECK(chip.levels().right == -32768);
  chip.tick();
  CHECK(chip.levels().left == 127 * 256);
  CHECK(chip.levels().right == 256);
  chip.tick(); // empty: they stay where they are
  CHECK(chip.levels().left == 127 * 256);
  CHECK(chip.levels().right == 256);
  CHECK((chip.read(kStatus) & 0x0a) == 0x0a);
}

TEST_CASE("Enhanced Sound Chip: the status, and an interrupt as a FIFO falls below half", "[easc]") {
  Rig rig;
  EnhancedSoundChip& chip = rig.chip;
  rig.fill(0, 0x3ff, 0x80);
  rig.fill(kRight, 0x3ff, 0x80);
  CHECK(chip.read(kStatus) == 0x0a); // both full
  chip.write(kInterruptOff, 0);
  CHECK_FALSE(chip.interrupt());
  int ticks = 0;
  while (!chip.interrupt() && ticks < 2000) {
    chip.tick();
    ++ticks;
  }
  CHECK(ticks == 0x3ff - 0x200 + 2);
  CHECK((chip.read(kStatus) & 0x01) != 0);
  CHECK(chip.interrupt()); // the second FIFO is below half too
  rig.fill(kRight, 0x100, 0x80);
  chip.read(kStatus);
  CHECK_FALSE(chip.interrupt());
}

TEST_CASE("Enhanced Sound Chip: the rate converter", "[easc]") {
  Rig rig;
  EnhancedSoundChip& chip = rig.chip;
  for (int i = 0; i < 0x300; ++i) {
    chip.write(0, static_cast<std::uint8_t>(i));
  }
  chip.write(kRateHigh, 0x7f); // half
  chip.write(kRateLow, 0xff);
  chip.write(kFormat, 0x80);
  for (int i = 0; i < 200; ++i) {
    chip.tick();
  }
  CHECK(chip.levels().left == (99 - 0x80) * 256);
}

TEST_CASE("Enhanced Sound Chip: compressed sound in 4 bits a sample", "[easc]") {
  Rig rig;
  EnhancedSoundChip& chip = rig.chip;
  // filter 1 is y = x + (60/64) y', at a shift of 4; filter 0 is x alone
  chip.write(kFilters + 3, 60);
  const auto block = [&](int parameters, int first) {
    chip.write(0, static_cast<std::uint8_t>(parameters));
    chip.write(0, static_cast<std::uint8_t>(first));
    rig.fill(0, 13, 0);
  };
  block(0x04, 0x21); // the low four bits first: 1, then 2
  block(0x14, 0x07);
  chip.write(kFormat, 2);
  chip.tick();
  CHECK(chip.levels().left == 0x1000 >> 4);
  chip.tick();
  CHECK(chip.levels().left == 0x2000 >> 4);
  chip.tick();
  CHECK(chip.levels().left == 0);
  for (int i = 3; i < 28; ++i) {
    chip.tick();
  }
  int expected = 0x7000 >> 4;
  for (int i = 0; i < 6; ++i) {
    chip.tick();
    CHECK(chip.levels().left == expected);
    expected = (expected * 60 + 32) >> 6;
  }
}

TEST_CASE("Enhanced Sound Chip: turning it on empties the FIFOs, and the interrupts start masked", "[easc]") {
  EnhancedSoundChip chip;
  CHECK(chip.read(kInterruptOff) == 1);
  CHECK(chip.read(kInterruptOff + kSecond) == 1);
  chip.write(0, 0x12);
  chip.write(kMode, 1);
  chip.write(0, 0xc0);
  chip.tick();
  CHECK(chip.levels().left == 0x40 * 256);
}
