// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/gf1/gravis_ultrasound.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdlib>
#include <span>
#include <vector>

namespace vitrine::devices {
namespace {

constexpr std::int64_t kClock = 1'000'000'000;
constexpr std::int64_t kSoundTicks = 1000; // a synth clock of 1 MHz
constexpr std::int64_t kMillisecond = kClock / 1000;

struct Bench {
  Bench() {
    synth.set_rates(1e6, 48000);
    card.set_synth(&synth);
  }
  void write(int number, int value) {
    card.write(0x103, static_cast<std::uint8_t>(number), time);
    card.write(0x105, static_cast<std::uint8_t>(value), time);
  }
  void write_word(int number, int value) {
    card.write(0x103, static_cast<std::uint8_t>(number), time);
    card.write(0x104, static_cast<std::uint8_t>(value), time);
    card.write(0x105, static_cast<std::uint8_t>(value >> 8), time);
  }
  int read(int number) {
    card.write(0x103, static_cast<std::uint8_t>(number), time);
    return card.read(0x105, time);
  }
  int read_word(int number) {
    card.write(0x103, static_cast<std::uint8_t>(number), time);
    const int low = card.read(0x104, time);
    return low | card.read(0x105, time) << 8;
  }
  void poke(int address, int value) {
    write_word(0x43, address);
    write(0x44, address >> 16);
    card.write(0x107, static_cast<std::uint8_t>(value), time);
  }
  // Out of its reset, with the converter and the interrupts on.
  void start() {
    write(0x4C, 0);
    write(0x4C, 7);
    card.write(0, 0x09, time);
  }
  // An address of the voice, in samples.
  void place(int number, int sample) {
    write_word(number, sample >> 7);
    write_word(number + 1, sample << 9 & 0xFFFF);
  }
  void run(std::int64_t ticks) {
    const std::int64_t end = time + ticks;
    while (card.next_event() < end) {
      card.run_to(card.next_event());
    }
    time = end;
    card.run_to(time);
  }

  StereoSynth synth{8192};
  GravisUltrasound card{{kClock, kSoundTicks}};
  std::int64_t time = 0;
};

} // namespace

TEST_CASE("The UltraSound's memory is found by a program", "[gf1]") {
  Bench bench;
  bench.start();
  bench.poke(0, 0xAA);
  bench.poke(0x40001, 0x55);
  bench.poke(0xFFFFF, 0x33);
  CHECK(bench.card.memory()[0] == 0xAA);
  CHECK(bench.card.memory()[0x40001] == 0x55);
  CHECK(bench.card.memory()[0xFFFFF] == 0x33);
  CHECK(bench.card.read(0x107, bench.time) == 0x33);
  CHECK(bench.card.read(0x0F, bench.time) == 0xFF); // the first revision
}

TEST_CASE("The UltraSound's register number reads back with its top bits set", "[gf1]") {
  // Epic Pinball's driver chooses the register of the active voices and wants CEh
  Bench bench;
  bench.card.write(0x103, 0x0E, bench.time);
  CHECK(bench.card.read(0x103, bench.time) == 0xCE);
}

TEST_CASE("The UltraSound's lines are those a program has latched", "[gf1]") {
  Bench bench;
  CHECK(bench.card.interrupt_line() == -1);
  bench.card.write(0, 0x4B, 0);
  bench.card.write(0x0B, 0x05, 0);
  bench.card.write(0, 0x0B, 0);
  bench.card.write(0x0B, 0x02, 0);
  CHECK(bench.card.interrupt_line() == 11);
  CHECK(bench.card.dma_channel() == 3);
}

TEST_CASE("The UltraSound takes samples by DMA", "[gf1]") {
  Bench bench;
  bench.start();
  bench.write_word(0x42, 0x100); // from 1000h
  bench.write(0x41, 0xA1);       // with the top bit turned over, and an interrupt at the end
  int moved = 0;
  while (moved < 100) {
    REQUIRE(bench.time < kMillisecond);
    if (bench.card.data_request()) {
      bench.card.dma_write(static_cast<std::uint8_t>(moved++), bench.time);
    } else {
      bench.run(kMillisecond / 1000);
    }
  }
  CHECK_FALSE(bench.card.interrupt());
  bench.card.terminal_count();
  CHECK(bench.card.interrupt());
  CHECK((bench.card.read(0x06, bench.time) & 0x80) != 0);
  CHECK_FALSE(bench.card.data_request());
  CHECK(bench.card.memory()[0x1000] == 0x80);
  CHECK(bench.card.memory()[0x1063] == (99 ^ 0x80));
  CHECK((bench.read(0x41) & 0x40) != 0); // which is also the answer to it
  CHECK_FALSE(bench.card.interrupt());
}

TEST_CASE("An UltraSound voice stops, loops or turns at its end", "[gf1]") {
  Bench bench;
  bench.start();
  bench.place(0x02, 100);
  bench.place(0x04, 200);
  bench.place(0x0A, 100);
  bench.write_word(0x01, 0x400); // a sample at a time
  const std::int64_t sample = kClock * 14 * 16 / 9'878'400;
  const auto place = [&bench] { return (bench.read_word(0x8A) << 16 | bench.read_word(0x8B)) >> 9; };
  SECTION("stops") {
    bench.write(0x00, 0x20);
    bench.run(sample * 50);
    CHECK(std::abs(place() - 150) <= 1);
    CHECK_FALSE(bench.card.interrupt());
    bench.run(sample * 100);
    CHECK(place() == 200);
    CHECK(bench.card.interrupt());
    CHECK((bench.read(0x80) & 0x81) == 0x81);
    CHECK(bench.read(0x8F) == 0x60); // the first voice's wave
    CHECK_FALSE(bench.card.interrupt());
    CHECK(bench.read(0x8F) == 0xE0);
  }
  SECTION("loops") {
    bench.write(0x00, 0x08);
    bench.run(sample * 150);
    CHECK(std::abs(place() - 150) <= 1);
  }
  SECTION("turns") {
    bench.write(0x00, 0x18);
    bench.run(sample * 130);
    CHECK(std::abs(place() - 170) <= 1);
    CHECK((bench.read(0x80) & 0x40) != 0);
  }
}

TEST_CASE("An UltraSound volume ramps to its end", "[gf1]") {
  Bench bench;
  bench.start();
  bench.write(0x07, 0x10);
  bench.write(0x08, 0xF0);
  bench.write(0x06, 0x3F);
  bench.write_word(0x09, 0x1000);
  bench.write(0x0D, 0x20);
  bench.run(kMillisecond / 2);
  const int halfway = bench.read_word(0x89);
  CHECK(halfway > 0x1000);
  CHECK(halfway < 0xF000);
  bench.run(5 * kMillisecond);
  CHECK(bench.read_word(0x89) == 0xF000);
  CHECK((bench.read(0x8D) & 0x81) == 0x81);
  CHECK(bench.read(0x8F) == 0xA0);
}

TEST_CASE("The UltraSound's timers interrupt every 80 and 320 microseconds", "[gf1]") {
  Bench bench;
  bench.start();
  bench.write(0x46, 256 - 10);
  bench.write(0x45, 0x04);
  bench.card.write(0x08, 0x04, bench.time);
  bench.card.write(0x09, 0x01, bench.time);
  bench.run(kMillisecond * 79 / 100);
  CHECK_FALSE(bench.card.interrupt());
  bench.run(kMillisecond * 2 / 100);
  CHECK(bench.card.interrupt());
  CHECK((bench.card.read(0x06, bench.time) & 0x04) != 0);
  CHECK((bench.card.read(0x08, bench.time) & 0xC0) == 0xC0);
  bench.write(0x45, 0x00);
  bench.write(0x45, 0x04);
  CHECK_FALSE(bench.card.interrupt());
  bench.run(kMillisecond * 80 / 100);
  CHECK(bench.card.interrupt());
}

TEST_CASE("The UltraSound plays a voice at its volume and its place", "[gf1]") {
  struct Heard {
    int left = 0;
    int right = 0;
  };
  const auto loudest = [](int volume, int pan) {
    Bench bench;
    bench.start();
    for (int index = 0; index < 64; ++index) {
      bench.poke(index, index < 32 ? 0x7F : 0x81);
    }
    bench.place(0x02, 0);
    bench.place(0x04, 64);
    bench.write_word(0x01, 0x400); // 689 Hz
    bench.write_word(0x09, volume);
    bench.write(0x0C, pan);
    bench.write(0x00, 0x08);
    bench.run(50 * kMillisecond);
    const std::span<const std::int16_t> samples = bench.synth.end_frame(50'000);
    Heard heard;
    for (std::size_t index = 0; index + 1 < samples.size(); index += 2) {
      heard.left = std::max(heard.left, std::abs(static_cast<int>(samples[index])));
      heard.right = std::max(heard.right, std::abs(static_cast<int>(samples[index + 1])));
    }
    return heard;
  };
  const Heard full = loudest(0xFFF0, 0);
  CHECK(full.left > 8000);
  CHECK(full.right == 0);
  const Heard half = loudest(0xEFF0, 15);
  CHECK(half.left == 0);
  CHECK(half.right > full.left * 45 / 100);
  CHECK(half.right < full.left * 55 / 100);
}

TEST_CASE("The UltraSound goes on from its saved state", "[gf1]") {
  Bench bench;
  bench.start();
  bench.place(0x04, 5000);
  bench.write_word(0x01, 0x333);
  bench.write(0x00, 0x08);
  bench.run(3 * kMillisecond);
  std::vector<std::byte> state;
  auto writer = emu::StateArchive::writer(state);
  bench.card.sync_state(writer);
  Bench other;
  other.time = bench.time;
  auto reader = emu::StateArchive::reader(state);
  other.card.sync_state(reader);
  bench.run(7 * kMillisecond);
  other.run(7 * kMillisecond);
  CHECK(bench.read_word(0x8A) == other.read_word(0x8A));
  CHECK(bench.read_word(0x8B) == other.read_word(0x8B));
}

TEST_CASE("A GF1 reset stops every voice and restores fourteen active voices", "[gf1]") {
  Bench bench;
  bench.write(0x0E, 31); // thirty-two voices would be selected
  CHECK(bench.read(0x8E) == 0xDF);
  bench.write(0x4C, 0); // stopped: running, converter and master interrupt all clear
  CHECK(bench.card.interrupt() == false);
  CHECK(bench.read(0x8E) == 0xCD); // (14 - 1), with C0h and the read-back bits
  bench.write(0x4C, 7);            // running, converter and master interrupt
  CHECK(bench.card.interrupt() == false);
}

TEST_CASE("A GF1 timer that counts from zero wraps after 256 periods", "[gf1]") {
  Bench bench;
  bench.start();
  bench.write(0x46, 0); // 256 * 80 microseconds for timer one
  bench.write(0x45, 0x04);
  bench.card.write(0x08, 0x04, bench.time);
  bench.card.write(0x09, 0x01, bench.time);
  bench.run(20 * kMillisecond);
  CHECK(bench.card.interrupt() == false);
  bench.run(480 * kMillisecond / 1000);
  CHECK(bench.card.interrupt());
  CHECK((bench.card.read(0x08, bench.time) & 0xC4) == 0xC4);
  bench.write(0x45, 0x00);
  CHECK(bench.card.read(0x08, bench.time) == 0xC0);
}

TEST_CASE("A GF1 MIDI byte is held until the PC board takes it", "[gf1]") {
  Bench bench;
  bench.card.write(0x101, 0xA5, bench.time);
  std::uint8_t value = 0;
  CHECK(bench.card.take_midi(value));
  CHECK(value == 0xA5);
  CHECK(bench.card.take_midi(value) == false);
}

} // namespace vitrine::devices
