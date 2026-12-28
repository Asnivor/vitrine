// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/svision_sound/svision_sound.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

using vitrine::devices::StereoSynth;
using vitrine::devices::SvisionSound;

namespace {

struct Chip {
  SvisionSound sound;
  StereoSynth synth;
  std::array<std::uint8_t, 0x10000> memory{};
  int bank = -1;
  int fetches = 0;
  int ends = 0;

  Chip() {
    synth.set_rates(SvisionSound::kClockHz, 48000.0);
    sound.reset();
  }
  void run(int clocks) {
    for (int i = 0; i < clocks; ++i) {
      const auto tick = sound.tick(synth, 0, [this](std::uint16_t address, int which) {
        bank = which;
        return memory[address];
      });
      fetches += tick.fetched ? 1 : 0;
      ends += tick.finished ? 1 : 0;
    }
  }
  // How many of the next `clocks` have a level on the right.
  int high_on_right(int clocks) {
    int high = 0;
    for (int i = 0; i < clocks; ++i) {
      run(1);
      high += sound.right() != 0 ? 1 : 0;
    }
    return high;
  }
};

} // namespace

TEST_CASE("Supervision sound: 125,000 over the frequency and one, four duties, a side each", "[svision_sound]") {
  Chip chip;
  chip.sound.write_channel(0, 0, 31); // 32 * 32 clocks a wave
  for (int duty = 0; duty < 4; ++duty) {
    chip.sound.write_channel(0, 2, static_cast<std::uint8_t>(0x40 | (duty << 4) | 9));
    INFO("duty " << duty);
    CHECK(chip.high_on_right(1024) == std::array<int, 4>{128, 256, 512, 768}[static_cast<std::size_t>(duty)]);
    CHECK(chip.sound.left() == 0);
  }
  chip.sound.reset();
  chip.sound.write_channel(1, 1, 1);
  chip.sound.write_channel(1, 2, 0x6A);
  chip.run(1);
  CHECK(chip.sound.left() == 10);
  CHECK(chip.sound.right() == 0);
}

TEST_CASE("Supervision sound: a channel that isn't always on plays for its length and one", "[svision_sound]") {
  Chip chip;
  chip.sound.write_channel(0, 1, 7);
  chip.sound.write_channel(0, 2, 0x25);
  chip.run(1);
  CHECK(chip.sound.right() == 0);
  chip.sound.write_channel(0, 3, 1);
  CHECK(chip.sound.right() == 5);
  chip.sound.length_tick();
  CHECK(chip.sound.right() == 5);
  chip.sound.length_tick();
  CHECK(chip.sound.right() == 0);
}

TEST_CASE("Supervision sound: the noise repeats after 32,767 steps, or 127", "[svision_sound]") {
  Chip chip;
  for (const auto& [control, period] : {std::pair{0x1F, 32767}, std::pair{0x1E, 127}}) {
    chip.sound.write_noise(0, 0x0F); // a step every eight clocks
    chip.sound.write_noise(2, static_cast<std::uint8_t>(control));
    const int mask = (control & 1) != 0 ? 0x7FFF : 0x7F;
    int steps = 0;
    do {
      chip.run(8);
      ++steps;
    } while ((chip.sound.noise_register() & mask) != mask && steps < 40000);
    INFO("control " << control);
    CHECK(steps == period);
  }
  // Only the control register sets it to ones again, and the rate is a table.
  chip.run(8);
  const auto before = chip.sound.noise_register();
  chip.sound.write_noise(0, 0x1F);
  chip.sound.write_noise(1, 5);
  CHECK(chip.sound.noise_register() == before);
  chip.run(8); // what was left of the old step
  const auto next = chip.sound.noise_register();
  chip.run(31);
  CHECK(chip.sound.noise_register() == next);
  chip.run(1);
  CHECK(chip.sound.noise_register() != next);
}

TEST_CASE("Supervision sound: samples of four bits at four rates, with a bank of their own", "[svision_sound]") {
  Chip chip;
  for (int rate = 0; rate < 4; ++rate) {
    chip.memory[0x9000] = 0xA5;
    chip.sound.write_sample(0, 0x00);
    chip.sound.write_sample(1, 0x90);
    chip.sound.write_sample(2, 1);
    chip.sound.write_sample(3, static_cast<std::uint8_t>(0x38 | rate));
    chip.sound.write_sample(4, 0x80);
    chip.fetches = 0;
    chip.ends = 0;
    const int clocks = 256 << rate;
    INFO("rate " << rate);
    chip.run(clocks - 1);
    CHECK(chip.fetches == 0);
    chip.run(1);
    CHECK(chip.fetches == 1);
    CHECK(chip.bank == 3);
    CHECK(chip.sound.left() == 10);
    CHECK(chip.sound.right() == 0);
    chip.run(clocks);
    CHECK(chip.sound.left() == 5);
    chip.run(clocks * 31 - 1);
    CHECK(chip.ends == 0);
    chip.run(1);
    CHECK(chip.ends == 1);
    CHECK(chip.fetches == 16);
  }
}

TEST_CASE("Supervision sound: a sample started again goes on, at the longest length", "[svision_sound]") {
  Chip chip;
  chip.memory[0x9010] = 0x70;
  chip.sound.write_sample(0, 0x00);
  chip.sound.write_sample(1, 0x90);
  chip.sound.write_sample(2, 1);
  chip.sound.write_sample(3, 0x0C);
  chip.sound.write_sample(4, 0x80);
  chip.run(256 * 33);
  CHECK(chip.ends == 1);
  chip.sound.write_sample(4, 0x80);
  chip.run(256);
  CHECK(chip.sound.left() == 7);
  CHECK(chip.sound.right() == 7);
  chip.run(256 * 8191);
  CHECK(chip.ends == 1);
  chip.run(256);
  CHECK(chip.ends == 2);
}

TEST_CASE("Supervision sound: a side's channels add up and are cut at fifteen", "[svision_sound]") {
  Chip chip;
  chip.sound.write_channel(0, 1, 7);
  chip.sound.write_channel(0, 2, 0x69);
  chip.sound.write_noise(0, 0xF9);
  chip.sound.write_noise(2, 0x17); // the register is all ones, so the noise is high
  chip.run(1);
  CHECK(chip.sound.right() == 15);
  CHECK(chip.sound.left() == 0);
  chip.sound.write_noise(0, 0xF4);
  CHECK(chip.sound.right() == 13);
}

TEST_CASE("Supervision sound: a state goes on the same", "[svision_sound]") {
  Chip first;
  first.memory[0x9000] = 0x7E;
  first.sound.write_channel(0, 0, 32);
  first.sound.write_channel(0, 2, 0x63);
  first.sound.write_noise(0, 0x0A);
  first.sound.write_noise(2, 0x1F);
  first.sound.write_sample(1, 0x90);
  first.sound.write_sample(2, 1);
  first.sound.write_sample(3, 0x0C);
  first.sound.write_sample(4, 0x80);
  first.run(300);
  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  first.sound.sync_state(writer);
  Chip second;
  second.memory = first.memory;
  auto reader = vitrine::emu::StateArchive::reader(saved);
  second.sound.sync_state(reader);
  int different = 0;
  for (int i = 0; i < 9000; ++i) {
    first.run(1);
    second.run(1);
    different += first.sound.left() != second.sound.left() || first.sound.right() != second.sound.right() ? 1 : 0;
  }
  CHECK(different == 0);
}
