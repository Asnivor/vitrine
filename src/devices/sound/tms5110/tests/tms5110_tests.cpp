// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The TMS5110A by its lines CTL and PDC, with a speech ROM that the tests make.

#include "devices/sound/tms5110/tms5110.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <utility>
#include <vector>

namespace {

using vitrine::devices::Tms5110;

constexpr int kFrameSamples = 200; // 25 ms
constexpr std::uint8_t kReset = 0;
constexpr std::uint8_t kLoadAddress = 2;
constexpr std::uint8_t kOutput = 4;
constexpr std::uint8_t kReadBit = 8;
constexpr std::uint8_t kSpeak = 10;
constexpr std::uint8_t kTestTalk = 14;

// Numbers with their highest bit first, in bytes that start at the lowest.
class Bits {
public:
  explicit Bits(std::size_t size) : bytes_(size) {}
  Bits& put(unsigned value, int width) {
    for (int bit = width - 1; bit >= 0; --bit) {
      bytes_.at(at_ / 8) |= static_cast<std::uint8_t>((value >> bit & 1) << at_ % 8);
      ++at_;
    }
    return *this;
  }
  [[nodiscard]] std::vector<std::uint8_t> take() { return std::move(bytes_); }

private:
  std::vector<std::uint8_t> bytes_;
  std::size_t at_ = 0;
};

void command(Tms5110& chip, std::uint8_t lines) {
  chip.write_ctl(lines);
  chip.write_pdc(true);
  chip.write_pdc(false);
}
void load_address(Tms5110& chip, unsigned address) {
  for (int nibble = 0; nibble < 5; ++nibble) {
    command(chip, kLoadAddress);
    command(chip, static_cast<std::uint8_t>(address >> (4 * nibble) & 0x0F));
  }
}

// A vowel of so many frames, and the end.
std::vector<std::uint8_t> vowel(int frames, unsigned pitch) {
  Bits bits(256);
  constexpr std::array<int, 10> kWidths = {5, 5, 4, 4, 4, 4, 4, 3, 3, 3};
  constexpr std::array<unsigned, 10> kValues = {20, 14, 6, 8, 7, 9, 7, 4, 3, 4};
  bits.put(12, 4).put(0, 1).put(pitch, 5);
  for (std::size_t index = 0; index < kValues.size(); ++index) {
    bits.put(kValues[index], kWidths[index]);
  }
  for (int frame = 1; frame < frames; ++frame) {
    bits.put(12, 4).put(1, 1).put(pitch, 5); // the same again
  }
  bits.put(15, 4);
  return bits.take();
}

} // namespace

TEST_CASE("TMS5110A: it is quiet until it is told to speak", "[tms5110]") {
  Tms5110 chip(vowel(4, 10));
  for (int count = 0; count < kFrameSamples; ++count) {
    CHECK(chip.sample() == -1);
  }
  CHECK_FALSE(chip.talking());
}

TEST_CASE("TMS5110A: a word is as long as its frames", "[tms5110]") {
  Tms5110 chip(vowel(8, 10));
  load_address(chip, 0);
  command(chip, kSpeak);
  CHECK(chip.talking());
  int loudest = 0;
  int samples = 0;
  while (chip.talking() && samples < 40 * kFrameSamples) {
    loudest = std::max(loudest, std::abs(int{chip.sample()}));
    ++samples;
  }
  CHECK(loudest > 2000);
  // eight frames, and up to two before them and after
  CHECK(samples >= 8 * kFrameSamples);
  CHECK(samples <= 12 * kFrameSamples);
  CHECK(chip.sample() == -1);
}

TEST_CASE("TMS5110A: TEST TALK shows on CTL1 whether it speaks", "[tms5110]") {
  Tms5110 chip(vowel(4, 10));
  const auto ask = [&chip] {
    command(chip, kTestTalk);
    chip.write_ctl(0);
    chip.write_pdc(true);
    chip.write_pdc(false);
    const std::uint8_t answer = chip.read_ctl();
    chip.write_pdc(true);
    chip.write_pdc(false);
    return answer;
  };
  CHECK(ask() == 0);
  load_address(chip, 0);
  command(chip, kSpeak);
  CHECK(ask() == 1);
  CHECK(chip.read_ctl() == 0); // the lines are the machine's again
  command(chip, kReset);
  CHECK(ask() == 0);
}

TEST_CASE("TMS5110A: READ BIT collects four bits of the speech ROM", "[tms5110]") {
  std::vector<std::uint8_t> rom(256);
  rom[0x12] = 0x0D; // 1, 0, 1, 1 from the lowest
  Tms5110 chip(rom);
  command(chip, kReadBit); // the ROM takes a whole address only after a read
  load_address(chip, 0x12);
  command(chip, kReadBit); // only starts the ROM
  for (int bit = 0; bit < 4; ++bit) {
    command(chip, kReadBit);
  }
  command(chip, kOutput);
  chip.write_ctl(0);
  chip.write_pdc(true);
  chip.write_pdc(false);
  CHECK(chip.read_ctl() == 0x0D);
}
