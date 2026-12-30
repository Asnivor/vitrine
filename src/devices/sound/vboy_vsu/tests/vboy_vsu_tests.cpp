// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/vboy_vsu/vboy_vsu.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

using vitrine::devices::VboyVsu;

constexpr std::uint32_t kVoices = 0x400;
constexpr std::uint32_t kStop = 0x580;

void write_voice(VboyVsu& chip, unsigned voice, unsigned which, unsigned value) {
  chip.write(kVoices + voice * 0x40 + which * 4, static_cast<std::uint8_t>(value));
}

// A wave that is full for `steps` of its 32; voice `voice` plays it at `pitch`.
void play(VboyVsu& chip, unsigned voice, unsigned pitch, std::uint32_t steps = 16) {
  for (std::uint32_t step = 0; step < steps; ++step) {
    chip.write(step * 4, 63);
  }
  write_voice(chip, voice, 1, 0xF0); // left only
  write_voice(chip, voice, 2, pitch & 0xFF);
  write_voice(chip, voice, 3, pitch >> 8);
  write_voice(chip, voice, 4, 0xF0);
  write_voice(chip, voice, 0, 0x80);
}

int left_after(VboyVsu& chip, int samples) {
  int level = 0;
  for (int count = 0; count < samples; ++count) {
    level = chip.sample().left;
  }
  return level;
}

} // namespace

TEST_CASE("Virtual Boy sound: level and pitch", "[vboy_vsu]") {
  constexpr int kFull = 63 * 29 >> 4;
  VboyVsu chip;
  play(chip, 0, 2048 - 1200); // a step every ten samples
  const auto first = chip.sample();
  CHECK(first.left == kFull);
  CHECK(first.right == 0);
  CHECK(left_after(chip, 159) == kFull);
  CHECK(left_after(chip, 1) == 0);
  CHECK(left_after(chip, 159) == 0);
  CHECK(left_after(chip, 1) == kFull);
}

TEST_CASE("Virtual Boy sound: waves are written in silence only", "[vboy_vsu]") {
  VboyVsu chip;
  play(chip, 0, 0);
  chip.write(0, 0);
  CHECK(chip.sample().left > 0);
  chip.write(kStop, 1);
  CHECK(chip.sample().left == 0);
  chip.write(0, 0);
  write_voice(chip, 0, 0, 0x80);
  CHECK(chip.sample().left == 0);
}

TEST_CASE("Virtual Boy sound: a voice stops by itself, and fades", "[vboy_vsu]") {
  constexpr int kUnit = 160; // samples in 3.84 ms
  VboyVsu chip;
  play(chip, 0, 0, 32);
  write_voice(chip, 0, 0, 0xA0 | 1); // two units
  CHECK(left_after(chip, 2 * kUnit) > 0);
  CHECK(left_after(chip, 1) == 0);

  play(chip, 1, 0, 32);
  write_voice(chip, 1, 4, 0x20); // two levels, 15.36 ms each
  write_voice(chip, 1, 5, 0x01);
  write_voice(chip, 1, 0, 0x80);
  const int loud = left_after(chip, 1);
  CHECK(left_after(chip, 4 * kUnit) < loud);
  CHECK(left_after(chip, 4 * kUnit) == 0);
  write_voice(chip, 1, 5, 0x03); // and again from the start
  CHECK(left_after(chip, 4 * kUnit) == loud);
}

TEST_CASE("Virtual Boy sound: the fifth voice slides out of its range and stops", "[vboy_vsu]") {
  VboyVsu chip;
  play(chip, 4, 1024);
  write_voice(chip, 4, 7, 0x10 | 0x08 | 1); // half as much again, every 0.96 ms
  write_voice(chip, 4, 5, 0x40);
  write_voice(chip, 4, 0, 0x80);
  CHECK(left_after(chip, 40) > 0); // 1536; the next would be 2304
  left_after(chip, 1);
  int most = 0;
  for (int count = 0; count < 400; ++count) {
    most = chip.sample().left > most ? 1 : most;
  }
  CHECK(most == 0);
}

TEST_CASE("Virtual Boy sound: the noise repeats after as many steps as its tap says", "[vboy_vsu]") {
  VboyVsu chip;
  constexpr unsigned kFastest = 2048 - 12; // a step a sample
  write_voice(chip, 5, 1, 0xFF);
  write_voice(chip, 5, 2, kFastest & 0xFF);
  write_voice(chip, 5, 3, kFastest >> 8);
  write_voice(chip, 5, 4, 0xF0);
  write_voice(chip, 5, 5, 7U << 4); // 28 steps
  write_voice(chip, 5, 0, 0x80);
  left_after(chip, 100);
  std::vector<int> levels;
  for (int count = 0; count < 56; ++count) {
    levels.push_back(chip.sample().right);
  }
  bool same = true;
  bool level = true;
  for (std::size_t index = 0; index < 28; ++index) {
    same = same && levels[index] == levels[index + 28];
    level = level && levels[index] == levels[0];
  }
  CHECK(same);
  CHECK_FALSE(level);
}

TEST_CASE("Virtual Boy sound: goes on from its state", "[vboy_vsu]") {
  VboyVsu chip;
  play(chip, 4, 1000);
  write_voice(chip, 4, 7, 0x11);
  write_voice(chip, 4, 5, 0x41);
  left_after(chip, 333);
  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  chip.sync_state(writer);
  VboyVsu other;
  auto reader = vitrine::emu::StateArchive::reader(saved);
  other.sync_state(reader);
  bool same = true;
  for (int count = 0; count < 3000; ++count) {
    same = same && chip.sample().left == other.sample().left;
  }
  CHECK(same);
}
