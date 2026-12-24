// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/tms9902/tms9902.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

namespace {

using vitrine::devices::Tms9902;

void load(Tms9902& chip, int value, int bits) {
  for (int bit = 0; bit < bits; ++bit) {
    chip.write(bit, (value >> bit & 1) != 0);
  }
}

// Two stop bits, no parity, eight data bits, the clock by three; 300 baud from 3 MHz.
void set_up(Tms9902& chip) {
  chip.write(31, true);
  load(chip, 0x43, 8);
  chip.write(13, false);
  load(chip, 0x4D0, 12);
}
constexpr std::int64_t kBit = 2 * 3 * 8 * 0xD0;

} // namespace

TEST_CASE("TMS9902: a character goes out at its rate and comes back in", "[tms9902]") {
  Tms9902 chip;
  set_up(chip);
  CHECK(chip.read(22));
  chip.write(16, true);
  load(chip, 0xA5, 8);
  CHECK(chip.read(22)); // at once into the shift register
  CHECK_FALSE(chip.read(23));

  // The output wired to the input.
  std::int64_t now = 0;
  std::vector<bool> bits;
  while (now < 12 * kBit) {
    chip.set_input(chip.output());
    if (now % kBit == kBit / 2) {
      bits.push_back(chip.output());
    }
    now += kBit / 8;
    chip.advance(now);
  }
  CHECK(bits == std::vector<bool>{false, true, false, true, false, false, true, false, true, true, true, true});
  CHECK(chip.read(21));
  int value = 0;
  for (int bit = 0; bit < 8; ++bit) {
    value |= chip.read(bit) ? 1 << bit : 0;
  }
  CHECK(value == 0xA5);
  CHECK_FALSE(chip.read(9));
  CHECK(chip.take_sent() == std::vector<std::uint8_t>{0xA5});
  CHECK_FALSE(chip.interrupt());
}

TEST_CASE("TMS9902: the interval timer", "[tms9902]") {
  Tms9902 chip;
  chip.write(31, true);
  load(chip, 0x43, 8);
  load(chip, 10, 8);
  chip.write(20, true);
  chip.advance(10 * 64 * 3 - 1);
  CHECK_FALSE(chip.interrupt());
  chip.advance(10 * 64 * 3);
  CHECK(chip.interrupt());
  chip.write(20, true);
  CHECK_FALSE(chip.interrupt());
  chip.advance(3 * 10 * 64 * 3);
  CHECK(chip.read(24)); // two more, unanswered
}
