// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The 6530 and 6532's ports, timer and edge detector, against their datasheets.

#include "devices/io/mos6530/mos6530.h"

#include <catch2/catch_test_macros.hpp>

namespace {

using vitrine::devices::Mos6530;

void run(Mos6530& chip, int cycles) {
  for (int cycle = 0; cycle < cycles; ++cycle) {
    chip.tick();
  }
}

} // namespace

TEST_CASE("6530: the ports read their pins where they are inputs", "[mos6530]") {
  Mos6530 chip(Mos6530::Part::Rriot6530);
  chip.reset();
  chip.set_port_a(0x5A);
  chip.set_port_b(0xC3);
  CHECK(chip.read(0) == 0x5A);
  CHECK(chip.read(2) == 0xC3);

  chip.write(1, 0xF0);
  chip.write(0, 0xA0);
  chip.write(3, 0x0F);
  chip.write(2, 0x05);
  CHECK(chip.read(1) == 0xF0);
  CHECK(chip.read(3) == 0x0F);
  CHECK(chip.port_a() == 0xAF);
  CHECK(chip.port_b() == 0xF5);
  CHECK(chip.read(0) == 0x0A); // the machine pulls the outputs of port A down
  CHECK(chip.read(2) == 0xC5); // but port B's come from the latch
}

TEST_CASE("6530: the timer counts by its divider and runs on once it has passed zero", "[mos6530]") {
  Mos6530 chip(Mos6530::Part::Rriot6530);
  chip.reset();
  chip.write(0x05, 10); // divided by 8
  CHECK(chip.peek(4) == 10);
  run(chip, 1);
  CHECK(chip.peek(4) == 9);
  run(chip, 8);
  CHECK(chip.peek(4) == 8);
  run(chip, 8 * 8);
  CHECK(chip.peek(4) == 0);
  CHECK(chip.peek(5) == 0);
  run(chip, 8);
  CHECK(chip.peek(4) == 0xFF);
  CHECK(chip.peek(5) == 0x80);
  CHECK_FALSE(chip.irq());
  run(chip, 5);
  CHECK(chip.peek(4) == 0xFA); // a cycle at a time

  CHECK(chip.read(4) == 0xFA);
  CHECK(chip.peek(5) == 0);
  run(chip, 3); // 8 cycles after it passed zero
  CHECK(chip.peek(4) == 0xF9);
  run(chip, 7);
  CHECK(chip.peek(4) == 0xF9);
}

TEST_CASE("6530: the timer's interrupt is chosen by A3", "[mos6530]") {
  Mos6530 chip(Mos6530::Part::Rriot6530);
  chip.reset();
  chip.write(0x0C, 2); // divided by 1, with the interrupt
  run(chip, 2);
  CHECK_FALSE(chip.irq());
  run(chip, 1);
  CHECK(chip.irq());
  static_cast<void>(chip.read(4)); // in the cycle it happens the flag stays
  CHECK(chip.peek(5) == 0x80);
  run(chip, 1);
  static_cast<void>(chip.read(0x0C));
  CHECK_FALSE(chip.irq());
}

TEST_CASE("6532: PA7's edges set a flag that reading takes away", "[mos6530]") {
  Mos6530 chip(Mos6530::Part::Riot6532);
  chip.reset();
  chip.set_port_a(0xFF);
  static_cast<void>(chip.read(5));
  chip.write(0x06, 0); // falling, with the interrupt
  chip.set_port_a(0x7F);
  CHECK(chip.irq());
  CHECK(chip.read(5) == 0x40);
  CHECK_FALSE(chip.irq());
  chip.set_port_a(0xFF);
  CHECK(chip.peek(5) == 0);
  chip.write(0x07, 0); // rising
  chip.set_port_a(0x7F);
  CHECK(chip.peek(5) == 0);
  chip.set_port_a(0xFF);
  CHECK(chip.peek(5) == 0x40);

  chip.write(0x17, 3); // the 6532's timer is at 14h
  run(chip, 1);
  CHECK(chip.peek(4) == 2);
  run(chip, 1024);
  CHECK(chip.peek(4) == 1);
}
