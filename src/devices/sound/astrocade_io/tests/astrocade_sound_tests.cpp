// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/astrocade_io/astrocade_sound.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

using vitrine::devices::AstrocadeSound;
using vitrine::devices::StereoSynth;

constexpr int kClockHz = 1'789'773;
constexpr int kFrame = kClockHz / 60;

struct Fixture {
  StereoSynth synth;
  AstrocadeSound sound{1};

  Fixture() {
    synth.set_rates(kClockHz, 48000);
    sound.set_volume(100);
    sound.reset(synth);
  }
  std::vector<std::int16_t> frames(int count) {
    std::vector<std::int16_t> left;
    for (int frame = 0; frame < count; ++frame) {
      sound.run_to(synth, kFrame);
      sound.end_frame(kFrame);
      const auto samples = synth.end_frame(kFrame);
      for (std::size_t index = 0; index < samples.size(); index += 2) {
        left.push_back(samples[index]);
      }
    }
    return left;
  }
};

int crossings(const std::vector<std::int16_t>& samples) {
  int count = 0;
  for (std::size_t index = 1; index < samples.size(); ++index) {
    count += samples[index - 1] < 0 && samples[index] >= 0 ? 1 : 0;
  }
  return count;
}

} // namespace

TEST_CASE("Astrocade tone", "[astrocade_sound]") {
  Fixture f;
  f.sound.write(4, 0);
  f.sound.write(0, 70);  // the master oscillator divides by 71
  f.sound.write(1, 28);  // tone A by 29, and by 2: 434.6 Hz
  f.sound.write(6, 0x0F);
  const auto heard = f.frames(120);
  const int count = crossings(heard);
  CHECK(count > 860);
  CHECK(count < 880);
  f.sound.write(6, 0x00);
  static_cast<void>(f.frames(60));
  const auto quiet = f.frames(10);
  CHECK(crossings(quiet) <= 1);
}

TEST_CASE("Astrocade noise", "[astrocade_sound]") {
  Fixture f;
  f.sound.write(7, 0xF0);
  CHECK(crossings(f.frames(30)) == 0); // set, but not let through
  f.sound.write(5, 0x20);
  CHECK(crossings(f.frames(60)) > 1000);
}

TEST_CASE("Astrocade sound state", "[astrocade_sound]") {
  Fixture f;
  f.sound.write(0, 40);
  f.sound.write(2, 9);
  f.sound.write(4, 0x5F);
  f.sound.write(5, 0x20);
  f.sound.write(6, 0xF0);
  f.sound.write(7, 0x70);
  static_cast<void>(f.frames(5));
  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  f.sound.sync_state(writer);
  f.synth.sync_state(writer);
  const auto first = f.frames(5);
  auto reader = vitrine::emu::StateArchive::reader(saved);
  f.sound.sync_state(reader);
  f.synth.sync_state(reader);
  CHECK(f.frames(5) == first);
}
