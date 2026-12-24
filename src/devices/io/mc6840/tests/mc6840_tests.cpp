// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/mc6840/mc6840.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::devices::Mc6840;

TEST_CASE("MC6840: the time of day, as the Poly sets it up", "[mc6840]") {
  Mc6840 timer;
  timer.chain_first_to_second(true);
  timer.reset();
  timer.write(1, 0x01);
  timer.write(0, 0x40); // the first: outside clock, interrupt
  timer.write(2, 0x00);
  timer.write(3, 0x63);
  timer.write(1, 0x82); // the second: inside clock, output
  timer.write(4, 0x13);
  timer.write(5, 0x9F);

  // Each fall of the second's output takes 2 x 5024 cycles, and the first counts a hundred.
  constexpr int kSecond = 2 * 5024 * 100;
  timer.advance(kSecond - 1);
  CHECK_FALSE(timer.interrupt());
  timer.advance(1);
  CHECK(timer.interrupt());
  CHECK(timer.read(1) == 0x83);
  CHECK(timer.interrupt());
  CHECK(timer.read(2) == 0x00);
  CHECK(timer.read(3) == 0x63);
  CHECK_FALSE(timer.interrupt());
}

TEST_CASE("MC6840: a square wave on the third output", "[mc6840]") {
  Mc6840 timer;
  timer.reset();
  timer.write(1, 0x01);
  timer.write(0, 0x00);
  timer.write(1, 0x00);
  timer.write(0, 0x82);
  timer.write(6, 0x00);
  timer.write(7, 0x09);
  timer.advance(9);
  CHECK_FALSE(timer.output(2));
  timer.advance(1);
  CHECK(timer.output(2));
  timer.advance(10);
  CHECK_FALSE(timer.output(2));
  timer.advance(100);
  CHECK(timer.take_changes(2) == 12);

  timer.set_gate(2, true);
  timer.advance(100);
  CHECK(timer.take_changes(2) == 0);
}

TEST_CASE("MC6840: a clock from outside, as the FM-11's 19,200 Hz", "[mc6840]") {
  Mc6840 timer;
  timer.reset();
  timer.write(1, 0x01);
  timer.write(0, 0x80); // the first: outside clock, output
  timer.write(2, 0x00);
  timer.write(3, 0x09);
  timer.advance(1000); // not its clock
  CHECK(timer.read(2) == 0x00);
  CHECK(timer.read(3) == 0x09);
  for (int edge = 0; edge < 9; ++edge) {
    timer.clock_input(0);
  }
  CHECK_FALSE(timer.output(0));
  timer.clock_input(0);
  CHECK(timer.output(0));
}

TEST_CASE("MC6840: the third timer's divider takes the clock from outside too", "[mc6840]") {
  Mc6840 timer;
  timer.reset();
  timer.write(0, 0x01); // the third: outside clock, divided by eight
  timer.write(1, 0x01);
  timer.write(0, 0x00);
  timer.write(6, 0x00);
  timer.write(7, 0x04);
  for (int edge = 0; edge < 8; ++edge) {
    timer.clock_input(2);
  }
  CHECK(timer.read(6) == 0x00);
  CHECK(timer.read(7) == 0x03);
}
