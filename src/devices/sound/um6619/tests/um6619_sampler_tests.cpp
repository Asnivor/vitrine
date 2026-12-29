// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/um6619/um6619_sampler.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

using vitrine::devices::Um6619Sampler;

namespace {

struct Sound {
  std::array<std::uint8_t, Um6619Sampler::kMemorySize> memory{};
  Um6619Sampler chip{memory};

  int next() { // the next sample's left side
    while (!chip.tick()) {
    }
    return chip.left();
  }
  // Voice 0 from 1000h, 40h samples, both sides at their loudest
  void start(unsigned pitch, std::uint8_t length) {
    chip.write(0x20, static_cast<std::uint8_t>(pitch & 0xFF));
    chip.write(0x30, static_cast<std::uint8_t>(pitch >> 8));
    chip.write(0x50, length);
    chip.write(0x70, 0x40);
    chip.write(0xE0, 0xFF);
    chip.write(0x17, 0xF0);
  }
};

} // namespace

TEST_CASE("UM6619: pitch, the end of a sample, and a loop", "[um6619]") {
  Sound sound;
  for (std::size_t at = 0; at < 0x40; ++at) {
    sound.memory[0x1000 + at] = static_cast<std::uint8_t>(0x80 + at);
  }
  sound.start(0x0400, 1);
  CHECK(sound.next() == 0);
  CHECK(sound.next() == 240 >> 4);
  CHECK(sound.next() == 480 >> 4);
  for (int count = 3; count < 0x40; ++count) {
    sound.next();
  }
  CHECK(sound.next() == 0); // it played once
  CHECK(sound.next() == 0);
  sound.start(0x0800, 0); // an octave up, and round
  CHECK(sound.next() == 0);
  CHECK(sound.next() == 480 >> 4);
  for (int count = 2; count < 0x20; ++count) {
    sound.next();
  }
  CHECK(sound.next() == 0);
  CHECK(sound.next() == 480 >> 4);
}

TEST_CASE("UM6619: a stream asks for more", "[um6619]") {
  Sound sound;
  sound.memory.fill(0x90);
  sound.chip.write(0x90, 1);
  sound.start(0x0400, 1);
  for (int count = 0; count < 0x3F; ++count) {
    sound.next();
  }
  CHECK_FALSE(sound.chip.stream_interrupt());
  CHECK((sound.chip.read(0x16) & 0x40) != 0);
  sound.next();
  CHECK(sound.chip.stream_interrupt());
  CHECK((sound.chip.read(0x16) & 0x40) != 0); // which ends the interrupt
  CHECK_FALSE(sound.chip.stream_interrupt());
  sound.memory.fill(0); // a nought ends it
  sound.next();
  CHECK(sound.chip.stream_interrupt());
  CHECK((sound.chip.read(0x16) & 0x40) == 0);
}

TEST_CASE("UM6619: an envelope rises and ends", "[um6619]") {
  Sound sound;
  sound.memory.fill(0xFF);
  sound.chip.write(0x40, 2);
  sound.chip.write(0xA0, 0x18);
  sound.chip.write(0xD0, 0x0F);
  sound.start(0x0400, 0);
  const int first = sound.next();
  int last = 0;
  for (int count = 0; count < 2000; ++count) {
    last = sound.next();
  }
  CHECK(first < 20);
  CHECK(last == 127 * 240 >> 4);
  sound.chip.write(0x17, 0x00);
  for (int count = 0; count < 200; ++count) {
    last = sound.next();
  }
  CHECK(last == 0);
}

TEST_CASE("UM6619: the timer", "[um6619]") {
  Sound sound;
  sound.chip.write(0x11, 0xFE); // twice five clocks
  sound.chip.write(0x12, 0xFF);
  sound.chip.write(0x14, 0xC0);
  for (int clock = 0; clock < 9; ++clock) {
    sound.chip.tick();
  }
  CHECK_FALSE(sound.chip.timer_interrupt());
  sound.chip.tick();
  CHECK(sound.chip.timer_interrupt());
  CHECK((sound.chip.read(0x14) & 0x40) != 0);
  CHECK_FALSE(sound.chip.timer_interrupt());
  sound.chip.write(0x14, 0);
  for (int clock = 0; clock < 20; ++clock) {
    sound.chip.tick();
  }
  CHECK_FALSE(sound.chip.timer_interrupt());
}
