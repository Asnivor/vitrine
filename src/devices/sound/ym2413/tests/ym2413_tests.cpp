// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/ym2413/ym2413.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <vector>

namespace {
using vitrine::devices::StereoSynth;
using vitrine::devices::Ym2413;
constexpr int kClock = 3'579'545;
constexpr int kFrame = kClock / 60;

struct Bench {
  Ym2413 chip;
  StereoSynth synth;
  std::vector<std::int16_t> sound;
  Bench() { synth.set_rates(kClock, 48000); }
  void set(int number, int value) {
    chip.write_address(static_cast<std::uint8_t>(number));
    chip.write_data(static_cast<std::uint8_t>(value));
  }
  void run() {
    chip.end_frame(kFrame, synth);
    const auto samples = synth.end_frame(kFrame);
    sound.insert(sound.end(), samples.begin(), samples.end());
  }
};

TEST_CASE("The YM2413 plays a note at its pitch and replays its state", "[ym2413][msx]") {
  Bench bench;
  bench.run();
  CHECK(std::ranges::all_of(bench.sound, [](auto sample) { return sample == 0; }));
  bench.sound.clear();
  // A flute at F-number 290 in block 4: 290 * 49716 / 2^(19-4) = 440 Hz.
  bench.set(0x30, 0x40);
  bench.set(0x10, 290 & 0xFF);
  bench.set(0x20, 0x10 | (4 << 1) | (290 >> 8));
  for (int frame = 0; frame < 30; ++frame) {
    bench.run();
  }
  const auto [low, high] = std::ranges::minmax(bench.sound);
  CHECK(high - low > 1000);
  int crossings = 0;
  for (std::size_t i = 24000; i + 2 < bench.sound.size(); i += 2) {
    crossings += bench.sound[i] < 0 && bench.sound[i + 2] >= 0 ? 1 : 0;
  }
  const double seconds = static_cast<double>(bench.sound.size() - 24000) / 2 / 48000;
  CHECK(crossings / seconds > 430);
  CHECK(crossings / seconds < 450);

  std::vector<std::byte> state;
  auto save = vitrine::emu::StateArchive::writer(state);
  bench.chip.sync_state(save);
  bench.synth.sync_state(save);
  Bench other;
  auto load = vitrine::emu::StateArchive::reader(state);
  other.chip.sync_state(load);
  other.synth.sync_state(load);
  bench.sound.clear();
  for (int frame = 0; frame < 5; ++frame) {
    bench.run();
    other.run();
  }
  CHECK(bench.sound == other.sound);
}
} // namespace
