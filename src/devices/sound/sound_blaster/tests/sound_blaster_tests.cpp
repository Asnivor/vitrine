// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/sound_blaster/sound_blaster.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <initializer_list>
#include <utility>

namespace vitrine::devices {
namespace {

struct Bench {
  explicit Bench(SoundBlaster::Model model) : card(config(model)) {
    synth.set_rates(1'000'000, 48'000);
    card.set_synth(&synth);
    card.write(6, 1, time);
    card.write(6, 0, time);
    time += 200;
    CHECK(card.read(0xE, time) == 0xFF);
    CHECK(card.read(0xA, time) == 0xAA);
  }
  static SoundBlaster::Config config(SoundBlaster::Model model) {
    SoundBlaster::Config result;
    result.model = model;
    return result;
  }
  void command(std::initializer_list<int> bytes) {
    for (const int byte : bytes) {
      time += 20;
      CHECK((card.read(0xC, time) & 0x80) == 0);
      card.write(0xC, static_cast<std::uint8_t>(byte), time);
    }
  }
  // Gives the card what it asks for until it interrupts, and counts the bytes or words.
  int transfer(int most = 10'000) {
    int moved = 0;
    while (!card.interrupt() && moved < most) {
      if (card.byte_request()) {
        card.dma_write(static_cast<std::uint8_t>(moved++));
      } else if (card.word_request()) {
        card.dma_write_word(static_cast<std::uint16_t>(moved++));
      } else if (card.next_event() == SoundBlaster::kNever) {
        break;
      } else {
        time = card.next_event();
        card.run_to(time);
      }
    }
    return moved;
  }

  StereoSynth synth{8192};
  SoundBlaster card;
  std::int64_t time = 0;
};

} // namespace

TEST_CASE("Sound Blaster: each DSP says its version", "[sound_blaster]") {
  using Model = SoundBlaster::Model;
  for (const auto& [model, major] :
       {std::pair{Model::k15, 1}, std::pair{Model::k20, 2}, std::pair{Model::kPro, 3}, std::pair{Model::k16, 4}}) {
    Bench bench(model);
    bench.command({0xE1});
    CHECK(bench.card.read(0xA, bench.time) == major);
    bench.command({0xE0, 0x55});
    (void)bench.card.read(0xA, bench.time);
    CHECK(bench.card.read(0xA, bench.time) == 0xAA);
  }
}

TEST_CASE("Sound Blaster: every input is heard until the mixer is told otherwise", "[sound_blaster]") {
  for (const auto model : {SoundBlaster::Model::kPro, SoundBlaster::Model::k16}) {
    Bench bench(model);
    CHECK(bench.card.fm_gain().left > 0);
    CHECK(bench.card.cd_gain().left == bench.card.fm_gain().left);
    CHECK(bench.card.cd_gain().right == bench.card.fm_gain().right);
    bench.card.write(4, 0x28, bench.time); // the disc's level, both sides
    bench.card.write(5, 0x0F, bench.time);
    CHECK(bench.card.cd_gain().left < bench.card.cd_gain().right);
  }
}

TEST_CASE("Sound Blaster: a block plays at its rate and ends with an interrupt", "[sound_blaster]") {
  Bench bench(SoundBlaster::Model::k15);
  bench.command({0xD1, 0x40, 256 - 1'000'000 / 8000, 0x14, 99, 0});
  const std::int64_t start = bench.time;
  CHECK(bench.transfer() == 100);
  CHECK(bench.time - start == 100 * 125);
  CHECK(bench.card.next_event() == SoundBlaster::kNever);
  (void)bench.card.read(0xE, bench.time);
  CHECK_FALSE(bench.card.interrupt());
}

TEST_CASE("Sound Blaster: automatic blocks go on until they are told to end", "[sound_blaster]") {
  Bench bench(SoundBlaster::Model::k20);
  bench.command({0x40, 0x83, 0x48, 49, 0, 0x1C});
  for (int block = 0; block < 3; ++block) {
    CHECK(bench.transfer() == 50);
    (void)bench.card.read(0xE, bench.time);
  }
  bench.command({0xDA});
  CHECK(bench.transfer() > 0);
  (void)bench.card.read(0xE, bench.time);
  CHECK(bench.transfer() == 0);
}

TEST_CASE("Sound Blaster: high speed takes no commands but a reset", "[sound_blaster]") {
  Bench bench(SoundBlaster::Model::k20);
  bench.command({0x40, 0xE9, 0x48, 99, 0, 0x91});
  CHECK((bench.card.read(0xC, bench.time + 100) & 0x80) != 0);
  CHECK(bench.transfer() == 100);
  CHECK((bench.card.read(0xC, bench.time + 100) & 0x80) == 0);
}

TEST_CASE("Sound Blaster 16: words in stereo at a rate in hertz", "[sound_blaster]") {
  Bench bench(SoundBlaster::Model::k16);
  bench.command({0x41, 0x27, 0x10, 0xB0, 0x30, 199, 0}); // 10 kHz, stereo and signed
  const std::int64_t start = bench.time;
  CHECK(bench.transfer() == 200);
  CHECK(bench.time - start == 100 * 100); // two words to a sample
  bench.card.write(4, 0x82, bench.time);
  CHECK((bench.card.read(5, bench.time) & 3) == 2);
  (void)bench.card.read(0xF, bench.time);
  CHECK_FALSE(bench.card.interrupt());
}

TEST_CASE("Sound Blaster: packed samples come several to a byte", "[sound_blaster]") {
  for (const auto& [command, samples] : {std::pair{0x75, 2}, std::pair{0x77, 3}, std::pair{0x17, 4}}) {
    Bench bench(SoundBlaster::Model::k20);
    bench.command({0xD1, 0x40, 0x83, command, 10, 0});
    const std::int64_t start = bench.time;
    CHECK(bench.transfer() == 11);
    CHECK(bench.time - start == (1 + 10 * samples) * 125);
  }
}

} // namespace vitrine::devices
