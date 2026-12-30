// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/tc8802/tc8802.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <utility>
#include <vector>

using namespace vitrine;
using devices::Tc8802;

namespace {

constexpr int kClock = 1'000'000;
constexpr int kFrame = 20'000; // 20 ms

// As the Socrates gives a command: with START low, high, and low again.
void command(Tc8802& chip, unsigned selected) {
  chip.write(static_cast<std::uint8_t>(selected));
  chip.write(static_cast<std::uint8_t>(selected | 0xC0));
  chip.write(static_cast<std::uint8_t>(selected));
}
void address(Tc8802& chip, unsigned value) {
  for (int nibble = 0; nibble < 5; ++nibble) {
    command(chip, value >> (4 * nibble) & 15U);
  }
}

// Fields one after another, their lowest bits first.
std::vector<std::uint8_t> packed(std::initializer_list<std::pair<unsigned, int>> fields) {
  std::vector<std::uint8_t> out;
  int bit = 0;
  for (const auto& [value, size] : fields) {
    for (int at = 0; at < size; ++at, ++bit) {
      if (bit % 8 == 0) {
        out.push_back(0);
      }
      out.back() = static_cast<std::uint8_t>(out.back() | (value >> at & 1U) << bit % 8);
    }
  }
  return out;
}

} // namespace

TEST_CASE("TC8802: its ROMs read out four bits at a time", "[tc8802]") {
  const std::vector<std::uint8_t> internal = {0xA5, 0x53, 0x4F};
  const std::vector<std::uint8_t> external = {0x29, 0x0E, 0x4C};
  Tc8802 chip;
  chip.set_roms(internal, external);
  chip.reset();
  const auto read = [&](int count) {
    std::vector<int> out;
    for (int index = 0; index < count; ++index) {
      command(chip, 0x20);
      out.push_back(chip.data());
    }
    return out;
  };
  address(chip, 0);
  CHECK(read(7) == std::vector<int>{0, 5, 10, 3, 5, 15, 4}); // the first turns the bus around
  command(chip, 0x14);
  command(chip, 0x10);
  address(chip, 1);
  CHECK(read(3) == std::vector<int>{4, 14, 0});
  address(chip, 0x4000); // an empty socket
  CHECK(read(2) == std::vector<int>{0, 15});
  command(chip, 0x38);
  CHECK(read(2) == std::vector<int>{15, 5}); // the reset chose the inside again, at its start
}

TEST_CASE("TC8802: a phrase lasts as long as its frames", "[tc8802]") {
  constexpr unsigned kLoud = 20U << 2;
  // a voiced frame, one that repeats it, a pause, and the end
  const auto speech = packed({{kLoud, 7},
                              {80, 7},
                              {40, 7},
                              {10, 5},
                              {12, 5},
                              {5, 4},
                              {6, 4},
                              {7, 4},
                              {8, 4},
                              {3, 3},
                              {4, 3},
                              {5, 3},
                              {kLoud | 3, 7},
                              {0, 7},
                              {0x7F, 7}});
  Tc8802 chip;
  chip.set_roms(speech, {});
  chip.set_clock(kClock);
  chip.reset();
  devices::StereoSynth synth(4096);
  synth.set_rates(kClock, 48'000);
  command(chip, 0x18); // source B, frames of 20 ms
  command(chip, 0x10);
  address(chip, 0);
  CHECK_FALSE(chip.busy());
  command(chip, 0x30);
  std::vector<int> loudest;
  while (chip.busy() && loudest.size() < 20) {
    chip.end_frame(kFrame, synth);
    int most = 0;
    for (const std::int16_t sample : synth.end_frame(kFrame)) {
      most = std::max(most, std::abs(static_cast<int>(sample)));
    }
    loudest.push_back(most);
  }
  // the three frames, then one that fades out; the chip notices the end with the sample after it
  REQUIRE(loudest.size() == 5);
  CHECK(loudest[1] > 500);
  CHECK(loudest[3] < loudest[1]);
}
