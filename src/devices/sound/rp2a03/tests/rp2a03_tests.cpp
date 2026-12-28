// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/rp2a03/rp2a03.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <initializer_list>
#include <utility>

using vitrine::devices::Rp2a03Sound;

namespace {

void run(Rp2a03Sound& sound, int cycles) {
  for (int cycle = 0; cycle < cycles; ++cycle) {
    sound.tick();
  }
}
void put(Rp2a03Sound& sound, std::initializer_list<std::pair<unsigned, std::uint8_t>> writes) {
  for (const auto& [reg, value] : writes) {
    sound.write(reg, value);
  }
}
// How often it goes from silence to sound.
int waves(Rp2a03Sound& sound, int cycles, unsigned voices) {
  int count = 0;
  bool before = sound.level(voices) != 0;
  for (int cycle = 0; cycle < cycles; ++cycle) {
    sound.tick();
    const bool now = sound.level(voices) != 0;
    count += now && !before ? 1 : 0;
    before = now;
  }
  return count;
}
constexpr int kSecond = 1'789'773;

} // namespace

TEST_CASE("2A03: the pulses", "[rp2a03]") {
  Rp2a03Sound sound(false);
  sound.power_on();
  put(sound, {{0x15, 0x03}, {0x00, 0xBF}, {0x01, 0x08}, {0x02, 253}, {0x03, 0x00}});
  const int heard = waves(sound, kSecond, 1);
  CHECK(heard >= 439);
  CHECK(heard <= 441); // 1789773 / 16 / 254
  CHECK(sound.level(2) == 0);
  sound.write(0x15, 0x00);
  run(sound, 4);
  CHECK(sound.level(3) == 0); // the triangle rests at its highest step
}

TEST_CASE("2A03: how long a voice sounds", "[rp2a03]") {
  Rp2a03Sound sound(false);
  sound.power_on();
  put(sound, {{0x17, 0x40}, {0x15, 0x01}, {0x00, 0x1F}, {0x02, 0xFF}, {0x03, 0x18}}); // two half pictures
  run(sound, 10);
  CHECK((sound.peek_status() & 1) != 0);
  run(sound, 20'000);
  CHECK((sound.peek_status() & 1) != 0);
  run(sound, 12'000);
  CHECK((sound.peek_status() & 1) == 0);
}

TEST_CASE("2A03: the interrupt of its frames", "[rp2a03]") {
  Rp2a03Sound sound(false);
  sound.power_on();
  sound.write(0x17, 0x00);
  run(sound, 29'000);
  CHECK_FALSE(sound.interrupt());
  run(sound, 1'000);
  CHECK(sound.interrupt());
  CHECK((sound.read_status() & 0x40) != 0);
  run(sound, 2);
  CHECK_FALSE(sound.interrupt());
  sound.write(0x17, 0x80); // five steps have none
  run(sound, 100'000);
  CHECK_FALSE(sound.interrupt());
}

TEST_CASE("2A03: triangle and noise", "[rp2a03]") {
  Rp2a03Sound sound(false);
  sound.power_on();
  put(sound, {{0x15, 0x0C}, {0x08, 0xFF}, {0x0A, 0x7E}, {0x0B, 0x02}});
  run(sound, 8'000);
  const int heard = waves(sound, kSecond, 4);
  CHECK(heard >= 86);
  CHECK(heard <= 89); // 1789773 / 32 / 639
  put(sound, {{0x0C, 0x3F}, {0x0E, 0x00}, {0x0F, 0x00}});
  run(sound, 100);
  CHECK(waves(sound, 40'000, 8) > 1'000);
}

TEST_CASE("2A03: samples", "[rp2a03]") {
  Rp2a03Sound sound(false);
  sound.power_on();
  put(sound, {{0x10, 0x8F}, {0x11, 0x40}, {0x12, 0x01}, {0x13, 0x01}, {0x15, 0x10}});
  int bytes = 0;
  int cycles = 0;
  std::uint16_t first = 0;
  while (!sound.interrupt() && cycles < 100'000) {
    sound.tick();
    ++cycles;
    if (sound.wants_sample()) {
      first = bytes == 0 ? sound.sample_address() : first;
      sound.take_sample(0xFF);
      ++bytes;
    }
  }
  CHECK(first == 0xC040);
  CHECK(bytes == 17);
  CHECK(cycles > 15 * 8 * 54);
  CHECK(cycles < 17 * 8 * 54);
  const int before = sound.level(16);
  CHECK(before > 0);
}
