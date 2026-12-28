// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/soc/snes_sound/snes_sound.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <span>
#include <vector>

using vitrine::devices::SnesSound;

namespace {

constexpr std::uint16_t kProgram = 0x0200;

struct Bench {
  void run(int time) {
    now += time;
    sound.run_to(now);
  }
  // Waits until the unit shows this at its first port.
  bool answers(std::uint8_t value) {
    for (int tries = 0; tries < 20000; ++tries) {
      if (sound.read_port(0) == value) {
        return true;
      }
      run(10);
    }
    return false;
  }
  // As a game sends its sound program, and begins it.
  bool send(std::initializer_list<std::uint8_t> program) {
    if (!answers(0xAA) || sound.read_port(1) != 0xBB) {
      return false;
    }
    const auto address = [this](std::uint8_t kind, std::uint8_t mark) {
      sound.write_port(1, kind);
      sound.write_port(2, kProgram & 0xFF);
      sound.write_port(3, kProgram >> 8);
      sound.write_port(0, mark);
      return answers(mark);
    };
    if (!address(1, 0xCC)) {
      return false;
    }
    std::uint8_t number = 0;
    for (const std::uint8_t byte : program) {
      sound.write_port(1, byte);
      sound.write_port(0, number);
      if (!answers(number++)) {
        return false;
      }
    }
    return address(0, static_cast<std::uint8_t>(number + 2));
  }
  // The S-DSP's registers, two bytes each in the program: mov $F2,#address / mov $F3,#value.
  static void put(std::vector<std::uint8_t>& program, std::uint8_t address, std::uint8_t value) {
    program.insert(program.end(), {0x8F, address, 0xF2, 0x8F, value, 0xF3});
  }

  SnesSound sound;
  std::int64_t now = 0;
};

} // namespace

TEST_CASE("The SNES' sound unit takes a program and begins it", "[snes_sound]") {
  Bench bench;
  // mov a,#$5A / mov $F5,a / here: mov a,$F6 / inc a / mov $F7,a / bra here
  REQUIRE(bench.send({0xE8, 0x5A, 0xC4, 0xF5, 0xE4, 0xF6, 0xBC, 0xC4, 0xF7, 0x2F, 0xF9}));
  bench.sound.write_port(2, 0x41);
  bench.run(100);
  CHECK(bench.sound.read_port(1) == 0x5A);
  CHECK(bench.sound.read_port(3) == 0x42);
}

TEST_CASE("The SNES' sound unit has timers of 8 and 64 kHz", "[snes_sound]") {
  Bench bench;
  // targets of 2 for the first and the third; on; then their counts to two ports, over and over
  REQUIRE(bench.send({0x8F, 0x02, 0xFA, 0x8F, 0x02, 0xFC, 0x8F, 0x05, 0xF1, // the values, and both on
                      0xE8, 0x00, 0x8D, 0x00,                               // sums in A and Y
                      0x60, 0x84, 0xFD, 0xC4, 0xF5,                         // here: clrc / adc a,$FD / mov $F5,a
                      0x2D, 0xDD, 0x60, 0x84, 0xFF, 0xFD, 0xCB, 0xF6, 0xAE, // the same with Y
                      0x2F, 0xF0}));
  bench.run(200);
  const int first = bench.sound.read_port(1);
  const int third = bench.sound.read_port(2);
  bench.run(256 * 2 * 20); // 20 of the slow one's, 160 of the fast one's
  const int slow = (bench.sound.read_port(1) - first) & 0xFF;
  const int fast = (bench.sound.read_port(2) - third) & 0xFF;
  CHECK(std::abs(slow - 20) <= 1);
  CHECK(std::abs(fast - 160) <= 2);
}

TEST_CASE("S-DSP: a looped sample at its pitch, on one side", "[s_dsp]") {
  std::vector<std::uint8_t> memory(vitrine::devices::SDsp::kMemorySize);
  vitrine::devices::SDsp dsp(
      std::span<std::uint8_t, vitrine::devices::SDsp::kMemorySize>(memory.data(), memory.size()));
  const auto run = [&dsp](int samples) {
    std::vector<std::array<int, 2>> found;
    while (static_cast<int>(found.size()) < samples) {
      if (dsp.step()) {
        found.push_back(dsp.sample());
      }
    }
    return found;
  };
  // One block of sixteen: eight high, eight low. The directory at 0100h, the block at 0200h.
  memory[0x101] = memory[0x103] = 0x02;
  memory[0x200] = 0xB3;
  std::fill_n(memory.begin() + 0x201, 4, std::uint8_t{0x77});
  std::fill_n(memory.begin() + 0x205, 4, std::uint8_t{0x99});
  dsp.write(0x5D, 0x01);
  dsp.write(0x6C, 0x20);
  dsp.write(0x0C, 0x7F);
  dsp.write(0x1C, 0x7F);
  dsp.write(0x00, 0x7F);
  dsp.write(0x01, 0x00);
  dsp.write(0x03, 0x10); // one to one
  dsp.write(0x07, 0x7F);
  dsp.write(0x4C, 0x01);
  run(40);
  const auto samples = run(1600);
  int periods = 0;
  int left = 0;
  int right = 0;
  for (std::size_t at = 1; at < samples.size(); ++at) {
    periods += samples[at - 1][0] < 0 && samples[at][0] >= 0 ? 1 : 0;
    left = std::max(left, std::abs(samples[at][0]));
    right = std::max(right, std::abs(samples[at][1]));
  }
  CHECK(std::abs(periods - 100) <= 1);
  CHECK(left > 8000);
  CHECK(right == 0);
  CHECK(dsp.read(0x08) != 0);

  dsp.write(0x5C, 0x01); // the note ends, 8 of 2048 a sample
  run(300);
  CHECK(dsp.read(0x08) == 0);
}

TEST_CASE("S-DSP: the echo comes later by its delay", "[s_dsp]") {
  std::vector<std::uint8_t> memory(vitrine::devices::SDsp::kMemorySize);
  vitrine::devices::SDsp dsp(
      std::span<std::uint8_t, vitrine::devices::SDsp::kMemorySize>(memory.data(), memory.size()));
  dsp.write(0x3D, 0x01); // noise in the first voice, heard by the echo alone
  dsp.write(0x4D, 0x01);
  dsp.write(0x00, 0x7F);
  dsp.write(0x07, 0x7F);
  dsp.write(0x0C, 0x00);
  dsp.write(0x2C, 0x7F);
  dsp.write(0x7F, 0x7F); // the filter lets the newest through
  dsp.write(0x6D, 0x80);
  dsp.write(0x7D, 0x01); // 16 ms: 512 samples
  dsp.write(0x5D, 0x01);
  dsp.write(0x6C, 0x1F);
  dsp.write(0x4C, 0x01);
  int silent = 0;
  for (int steps = 0; steps < 40000 && dsp.sample()[0] == 0; ++steps) {
    silent += dsp.step() ? 1 : 0;
  }
  CHECK(silent > 505);
  CHECK(silent < 530);
  CHECK(std::ranges::any_of(memory.begin() + 0x8000, memory.begin() + 0x8800,
                            [](std::uint8_t byte) { return byte != 0; }));
  CHECK(std::ranges::all_of(memory.begin() + 0x8800, memory.end(), [](std::uint8_t byte) { return byte == 0; }));
}
