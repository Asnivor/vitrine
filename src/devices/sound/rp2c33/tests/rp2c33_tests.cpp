// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/rp2c33/rp2c33.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using vitrine::devices::Rp2c33Sound;

namespace {

constexpr int kSecond = 1'789'773;

// A square of 64 steps at the given pitch.
Rp2c33Sound square(std::uint16_t pitch) {
  Rp2c33Sound sound;
  sound.write(0x4089, 0x80);
  for (int step = 0; step < 64; ++step) {
    sound.write(static_cast<std::uint16_t>(0x4040 + step), step < 32 ? 63 : 0);
  }
  sound.write(0x4089, 0);
  sound.write(0x408A, 0xE8);
  sound.write(0x4080, 0xA0); // still, 32
  sound.write(0x4082, static_cast<std::uint8_t>(pitch));
  sound.write(0x4083, static_cast<std::uint8_t>(pitch >> 8));
  return sound;
}

int rises(Rp2c33Sound& sound, int cycles) {
  int count = 0;
  bool high = sound.level() > Rp2c33Sound::kMost / 2;
  for (int cycle = 0; cycle < cycles; ++cycle) {
    sound.tick();
    const bool now = sound.level() > Rp2c33Sound::kMost / 2;
    count += now && !high ? 1 : 0;
    high = now;
  }
  return count;
}

} // namespace

TEST_CASE("RP2C33: a wave has its pitch", "[rp2c33]") {
  // pitch * clock / 65536 / 64
  Rp2c33Sound sound = square(1031);
  const int heard = rises(sound, kSecond);
  CHECK(heard >= 438);
  CHECK(heard <= 441);
}

TEST_CASE("RP2C33: the table bends the pitch", "[rp2c33]") {
  Rp2c33Sound sound = square(1031);
  sound.write(0x4085, 0x20);
  sound.write(0x4084, 0x80 | 32); // (32 * 32 / 16 = 64) of 64: twice as high
  const int heard = rises(sound, kSecond);
  CHECK(heard >= 876);
  CHECK(heard <= 882);
}

TEST_CASE("RP2C33: an envelope falls to nothing", "[rp2c33]") {
  Rp2c33Sound sound = square(1031);
  sound.write(0x408A, 1);
  sound.write(0x4080, 0x00); // down, a step each 8 * 2 cycles
  for (int cycle = 0; cycle < 8 * 2 * 31; ++cycle) {
    sound.tick();
  }
  CHECK((sound.read(0x4090, 0) & 0x3F) == 1);
  for (int cycle = 0; cycle < 16; ++cycle) {
    sound.tick();
  }
  CHECK((sound.read(0x4090, 0x40) & 0x7F) == 0x40);
}

TEST_CASE("RP2C33: the wave is written only with its switch on", "[rp2c33]") {
  Rp2c33Sound sound;
  sound.write(0x4040, 9);
  sound.write(0x4089, 0x80);
  CHECK(sound.read(0x4040, 0) == 0);
  sound.write(0x4040, 9);
  CHECK(sound.read(0x4040, 0xC0) == 0xC9);
}
