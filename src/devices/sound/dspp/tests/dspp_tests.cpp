// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/dspp/dspp.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <initializer_list>
#include <vector>

using namespace vitrine;

namespace {

constexpr std::uint16_t kSleep = 0x8380;

constexpr std::uint16_t immediate(int value) { return static_cast<std::uint16_t>(0xC000 | (value & 0x1FFF)); }
constexpr std::uint16_t address(unsigned at) { return static_cast<std::uint16_t>(0x8000 | at); }
constexpr std::uint16_t move_to(unsigned at) { return static_cast<std::uint16_t>(0x9800 | at); }

struct Bench {
  std::vector<std::uint16_t> memory = std::vector<std::uint16_t>(64);
  devices::Dspp dsp;

  std::uint16_t dma_read(std::uint32_t at) { return memory.at(at / 2); }
  void dma_write(std::uint32_t at, std::uint16_t value) { memory.at(at / 2) = value; }

  void load(std::initializer_list<std::uint16_t> words) {
    unsigned at = 0;
    for (const std::uint16_t word : words)
      dsp.write_program(at++, word);
    dsp.write_control(1);
  }
  void run(int ticks) { dsp.run(ticks, *this); }
};

} // namespace

TEST_CASE("DSPP: arithmetic goes through the accumulator to an address", "[dspp]") {
  Bench bench;
  bench.load({0x4520, immediate(1000), immediate(-200), // the sum of two operands, into the accumulator
              0x2010, address(0x301),                   // its negative, kept in the operand that is left over
              kSleep});
  bench.run(400);
  CHECK(bench.dsp.read_output(1) == static_cast<std::uint16_t>(-800));
  CHECK(bench.dsp.asleep());
}

TEST_CASE("DSPP: a word from the processor reaches the converter", "[dspp]") {
  Bench bench;
  bench.load({move_to(0x3FE), address(0x005), move_to(0x3FF), immediate(-3), kSleep});
  bench.dsp.write_input(5, 0x1234);
  bench.run(devices::Dspp::kDefaultFrame + 1);
  const auto [left, right] = bench.dsp.take_output();
  CHECK(left == 0x1234);
  CHECK(right == -3);
  // Nothing new: the converter holds what it has.
  CHECK(bench.dsp.take_output().first == 0x1234);
}

TEST_CASE("DSPP: locked to the converter, a frame waits for it", "[dspp]") {
  Bench bench;
  bench.load({move_to(0x3EB), 0xF000, // 8000h: a number at the top end of the word
              move_to(0x3EE), immediate(7), kSleep});
  bench.run(20);
  CHECK(bench.dsp.take_interrupt());
  bench.run(5000);
  CHECK_FALSE(bench.dsp.take_interrupt());
  bench.dsp.dac_tick();
  bench.run(20);
  CHECK(bench.dsp.take_interrupt());
  CHECK(bench.dsp.read_output(0xEE) == 7);
}

TEST_CASE("DSPP: a queue goes over to its next block and round again", "[dspp]") {
  Bench bench;
  for (std::size_t i = 0; i < 16; ++i)
    bench.memory[i] = static_cast<std::uint16_t>(100 + i);
  bench.dsp.write_dma(2, 0, 0);  // samples 0 to 3
  bench.dsp.write_dma(2, 1, 4);  // 8 bytes
  bench.dsp.write_dma(2, 2, 16); // then 8 and 9, over and over
  bench.dsp.write_dma(2, 3, 0);
  bench.dsp.enable(1U << 2);
  bench.load({move_to(0x300), address(0x0F2), kSleep});
  std::vector<int> heard;
  for (int i = 0; i < 9; ++i) {
    bench.dsp.restart_frame(true);
    bench.run(40);
    heard.push_back(bench.dsp.read_output(0));
  }
  CHECK(heard == std::vector<int>{100, 101, 102, 103, 108, 109, 108, 109, 108});
  CHECK(bench.dsp.take_rollovers() == 1U << 2);
}

TEST_CASE("DSPP: what the program puts into an output queue ends up in memory", "[dspp]") {
  Bench bench;
  bench.dsp.write_dma(16, 0, 64);
  bench.dsp.write_dma(16, 1, 4);
  bench.dsp.enable(1U << 16);
  bench.load({move_to(0x3F0), immediate(1), move_to(0x3F0), immediate(2), move_to(0x3F0), immediate(3), move_to(0x3F0),
              immediate(4), kSleep});
  bench.run(40);
  CHECK(std::vector<std::uint16_t>(bench.memory.begin() + 32, bench.memory.begin() + 36) ==
        std::vector<std::uint16_t>{1, 2, 3, 4});
  // It had no next block, so it is off.
  CHECK(bench.dsp.enabled() == 0);
}

TEST_CASE("DSPP: the semaphore says whose word it is and who has read it", "[dspp]") {
  Bench bench;
  bench.dsp.write_semaphore(0x55);
  CHECK(bench.dsp.semaphore() == 0x80055);
  bench.load({move_to(0x3EC), immediate(0), kSleep});
  bench.run(10);
  CHECK(bench.dsp.semaphore() == 0x90055);
  bench.load({move_to(0x3ED), immediate(0x66), kSleep});
  bench.dsp.restart_frame(true);
  bench.run(10);
  CHECK(bench.dsp.semaphore() == 0x40066);
  bench.dsp.acknowledge_semaphore();
  CHECK(bench.dsp.semaphore() == 0x60066);
}
