// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/i80130/i80130.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::devices::I80130;

namespace {

void start_interrupts(I80130& chip) {
  chip.write(0, 0x13); // one controller, edges, a fourth word
  chip.write(2, 0x20); // vectors from 20h
  chip.write(2, 0x01); // an 8086's
  chip.write(2, 0x00); // all let through
}

void start_timer(I80130& chip, int channel, int mode, int count) {
  chip.write(14, static_cast<std::uint8_t>(channel << 6 | 0x30 | mode << 1));
  chip.write(8 + channel * 2, static_cast<std::uint8_t>(count));
  chip.write(8 + channel * 2, static_cast<std::uint8_t>(count >> 8));
}

} // namespace

TEST_CASE("80130: SYSTICK's one-clock pulses interrupt, however far the time jumps", "[i80130]") {
  I80130 chip(3, 7);
  chip.reset();
  // The mode takes the output high, which is an edge: the interrupts are set up after it, and forget what came before.
  start_timer(chip, I80130::kSystick, 2, 1000);
  start_interrupts(chip);
  chip.run_to(500);
  CHECK_FALSE(chip.interrupt());
  chip.run_to(1900); // over the pulse's end
  REQUIRE(chip.interrupt());
  CHECK(chip.acknowledge() == 0x23);
  CHECK_FALSE(chip.interrupt());
  chip.write(0, 0x20);
  chip.run_to(3100);
  CHECK(chip.interrupt());
}

TEST_CASE("80130: the next event is no later than an output's change", "[i80130]") {
  I80130 chip(3, 7);
  chip.reset();
  start_interrupts(chip);
  start_timer(chip, I80130::kDelay, 0, 300);
  int steps = 0;
  while (!chip.interrupt() && steps < 1000) {
    chip.run_to(chip.next_event());
    ++steps;
  }
  CHECK(chip.acknowledge() == 0x27);
  CHECK(steps < 10);
}

TEST_CASE("80130: BAUD counts by itself", "[i80130]") {
  I80130 chip(3, 7);
  chip.reset();
  start_timer(chip, I80130::kBaud, 3, 100);
  int falls = 0;
  for (int clock = 7; clock <= 10'000; clock += 7) {
    falls += chip.run_baud_to(clock);
  }
  CHECK(falls >= 98);
  CHECK(falls <= 100);
}
