// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/upd7752/upd7752.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <vector>

namespace {
using vitrine::devices::StereoSynth;
using vitrine::devices::Upd7752;
constexpr int kClock = 4'000'000;
constexpr int kFrame = kClock / 100; // 10 ms: one of the chip's frames in mode 0

struct Bench {
  Upd7752 chip;
  StereoSynth synth;
  std::vector<std::int16_t> sound;
  Bench() {
    chip.set_clock(kClock);
    synth.set_rates(kClock, 48000);
    chip.reset();
  }
  void run() {
    chip.end_frame(kFrame, synth);
    const auto samples = synth.end_frame(kFrame);
    sound.insert(sound.end(), samples.begin(), samples.end());
  }
  void send(std::array<int, 7> frame) {
    for (const int value : frame) {
      REQUIRE((chip.read(0) & Upd7752::kRequest) != 0);
      chip.write(0, static_cast<std::uint8_t>(value));
    }
  }
};

TEST_CASE("The uPD7752 asks for a frame of seven bytes at a time", "[upd7752][pc6001]") {
  Bench bench;
  auto& chip = bench.chip;
  CHECK(chip.read(0) == 0);
  chip.write(2, 0);
  chip.write(3, 0xFE);
  CHECK(chip.read(0) == 0xE0); // busy, an external message, a byte wanted
  CHECK(chip.take_request());
  CHECK_FALSE(chip.take_request());
  bench.send({0x09, 0, 0, 0, 0, 0, 0xF0}); // one voiced frame at full amplitude
  CHECK(chip.read(0) == 0xA0);             // full: nothing wanted until it starts
  bench.run();
  CHECK(chip.read(0) == 0xE0);
  bench.send({0x00, 0, 0, 0, 0, 0, 0}); // a frame count of zero ends it
  bench.run();
  CHECK(chip.read(0) == 0x20);
}

TEST_CASE("A uPD7752 frame repeated N times takes one byte for each after the first", "[upd7752][pc6001]") {
  Bench bench;
  bench.chip.write(3, 0xFE);
  bench.send({0x19, 0, 0, 0, 0, 0, 0xF0}); // three
  for (int repeat = 0; repeat < 2; ++repeat) {
    bench.run();
    REQUIRE(bench.chip.read(0) == 0xE0);
    bench.chip.write(0, 0xF0);
    CHECK(bench.chip.read(0) == 0xA0);
  }
  bench.run();
  bench.send({0, 0, 0, 0, 0, 0, 0});
  bench.run();
  CHECK((bench.chip.read(0) & Upd7752::kBusy) == 0);
}

TEST_CASE("The uPD7752 speaks, and stops with an error when it is kept waiting", "[upd7752][pc6001]") {
  Bench bench;
  bench.chip.write(3, 0xFE);
  for (int frame = 0; frame < 10; ++frame) {
    bench.send({0x09, 0, 0, 0, 0, 0, 0xF0});
    bench.run();
  }
  const auto [low, high] = std::ranges::minmax(bench.sound);
  CHECK(high - low > 1000);
  CHECK(high < 32000);
  bench.run();
  CHECK(bench.chip.read(0) == Upd7752::kError);
}

TEST_CASE("A uPD7752 state replays its speech", "[upd7752][pc6001]") {
  Bench bench;
  bench.chip.write(3, 0xFE);
  for (int frame = 0; frame < 5; ++frame) {
    bench.send({0x08, 0x10, 0x08, 0, 0, 0, 0xF1}); // noise, with moving formants
    bench.run();
  }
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
    for (Bench* one : {&bench, &other}) {
      one->send({0x08, 0x10, 0x08, 0, 0, 0, 0xF1});
      one->run();
    }
  }
  CHECK(bench.sound == other.sound);
}

TEST_CASE("The uPD7752 reset clears mode, status and parameter writes", "[upd7752][pc6001]") {
  Bench bench;
  bench.chip.write(2, 7);
  bench.chip.write(3, 0xFE);
  CHECK(bench.chip.read(0) == 0xE0);

  bench.chip.reset();

  CHECK(bench.chip.read(0) == 0);
  bench.chip.write(0, 0xFF);
  CHECK(bench.chip.read(0) == 0);
  bench.chip.write(3, 5);
  CHECK(bench.chip.read(0) == 0x10);
  bench.chip.write(3, 0xFF);
  CHECK(bench.chip.read(0) == 0);
}

TEST_CASE("The uPD7752 requests every external parameter and flags each edge", "[upd7752][pc6001]") {
  Bench bench;
  bench.chip.write(2, 0);
  bench.chip.write(3, 0xFE);

  CHECK(bench.chip.read(0) == 0xE0);
  CHECK(bench.chip.take_request());
  CHECK_FALSE(bench.chip.take_request());

  for (int i = 0; i < 6; ++i) {
    bench.chip.write(0, static_cast<std::uint8_t>(i));
    CHECK((bench.chip.read(0) & Upd7752::kRequest) != 0);
    CHECK(bench.chip.take_request());
  }
  bench.chip.write(0, 0xF0);
  CHECK(bench.chip.read(0) == 0xA0);
  CHECK_FALSE(bench.chip.take_request());
}

TEST_CASE("The uPD7752 ignores parameters outside an external message", "[upd7752][pc6001]") {
  Bench bench;
  bench.chip.write(0, 0x55);
  bench.chip.write(2, 3);
  bench.chip.write(0, 0x55);
  CHECK(bench.chip.read(0) == 0);

  bench.chip.write(3, 0xFE);
  bench.chip.write(3, 0xFF);
  bench.chip.write(0, 0x55);
  CHECK(bench.chip.read(0) == 0);
}

TEST_CASE("The uPD7752 rejects unsupported ROM phrase commands", "[upd7752][pc6001]") {
  Bench bench;
  bench.chip.write(3, 4);
  CHECK(bench.chip.read(0) == 0);
  bench.chip.write(3, 5);
  CHECK(bench.chip.read(0) == Upd7752::kError);
  bench.chip.write(3, 0xFE);
  CHECK(bench.chip.read(0) == 0xE0);
  bench.chip.write(3, 0xFF);
  CHECK(bench.chip.read(0) == 0);
}

TEST_CASE("A uPD7752 saved between parameter bytes continues the same frame", "[upd7752][pc6001]") {
  Bench bench;
  bench.chip.write(2, 0);
  bench.chip.write(3, 0xFE);
  bench.chip.write(0, 0x09);
  bench.chip.write(0, 0x10);

  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  bench.chip.sync_state(writer);
  bench.synth.sync_state(writer);

  Bench other;
  other.chip.write(2, 0);
  auto reader = vitrine::emu::StateArchive::reader(state);
  other.chip.sync_state(reader);
  other.synth.sync_state(reader);
  reader.finish();

  for (Bench* one : {&bench, &other}) {
    for (const std::uint8_t value :
         {std::uint8_t{0}, std::uint8_t{0}, std::uint8_t{0}, std::uint8_t{0}, std::uint8_t{0xF0}}) {
      REQUIRE((one->chip.read(0) & Upd7752::kRequest) != 0);
      one->chip.write(0, value);
    }
  }
  bench.run();
  other.run();

  for (Bench* one : {&bench, &other}) {
    one->send({0, 0, 0, 0, 0, 0, 0});
  }
  bench.run();
  other.run();

  CHECK(bench.chip.read(0) == 0x20);
  CHECK(other.chip.read(0) == 0x20);
  CHECK(bench.sound == other.sound);
}

} // namespace
