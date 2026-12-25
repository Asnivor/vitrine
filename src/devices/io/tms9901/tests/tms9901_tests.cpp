// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/tms9901/tms9901.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::devices::Tms9901;

namespace {

constexpr int kTick = 64;

void set_interval(Tms9901& chip, int interval, std::int64_t time) {
  chip.write(0, true, time);
  for (int bit = 0; bit < 14; ++bit) {
    chip.write(bit + 1, (interval >> bit & 1) != 0, time);
  }
  chip.write(0, false, time);
}

} // namespace

TEST_CASE("TMS9901: interrupts and their masks", "[tms9901]") {
  Tms9901 chip;
  chip.reset(0);
  chip.set_interrupt_pin(2, false);
  CHECK_FALSE(chip.interrupt());
  CHECK_FALSE(chip.read(2, 0));
  CHECK(chip.read(8, 0));
  chip.write(2, true, 0);
  CHECK(chip.interrupt());
  chip.set_interrupt_pin(2, true);
  CHECK_FALSE(chip.interrupt());
}

TEST_CASE("TMS9901: ports share pins with interrupts and become outputs when written", "[tms9901]") {
  Tms9901 chip;
  chip.reset(0);
  chip.set_interrupt_pin(12, false);
  CHECK_FALSE(chip.read(26, 0)); // port 10
  CHECK(chip.port(9, true));
  CHECK_FALSE(chip.port(9, false));
  chip.write(25, false, 0);
  CHECK_FALSE(chip.port(9, true));
  CHECK_FALSE(chip.read(13, 0)); // interrupt 13 is the same pin
  chip.write(25, true, 0);
  CHECK(chip.read(13, 0));
}

TEST_CASE("TMS9901: the interval timer takes interrupt 3", "[tms9901]") {
  Tms9901 chip;
  chip.reset(0);
  set_interval(chip, 10, 0);
  chip.write(3, true, 0);
  chip.advance(9 * kTick);
  CHECK_FALSE(chip.interrupt());
  // The count is latched as clock mode begins.
  chip.write(0, true, 9 * kTick);
  CHECK(chip.read(1, 9 * kTick));
  CHECK_FALSE(chip.read(2, 9 * kTick));
  CHECK(chip.read(15, 9 * kTick));
  chip.write(0, false, 9 * kTick);
  chip.advance(10 * kTick);
  CHECK(chip.interrupt());
  chip.write(3, true, 10 * kTick); // which also says it is dealt with
  CHECK_FALSE(chip.interrupt());
  chip.advance(20 * kTick);
  CHECK(chip.interrupt());
  // A 0 to bit 15 in clock mode resets the chip.
  chip.write(0, true, 20 * kTick);
  chip.write(15, false, 20 * kTick);
  CHECK_FALSE(chip.interrupt());
}
