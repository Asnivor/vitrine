// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/mn1271/mn1271.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using vitrine::devices::Mn1271;

TEST_CASE("MN1271: ports of inputs and outputs", "[mn1271]") {
  Mn1271 chip;
  chip.write(0x02, 0xCF); // port B
  chip.write(0x03, 0x42);
  chip.set_port(Mn1271::kPortB, 0x10);
  CHECK(chip.read(0x02) == 0xCF);
  CHECK(chip.read(0x03) == 0x52);
  CHECK(chip.port(Mn1271::kPortB) == 0x52);
  CHECK(chip.port(Mn1271::kPortA) == 0xFF);
}

TEST_CASE("MN1271: a short timer's period, flag and wave", "[mn1271]") {
  Mn1271 chip;
  chip.write(0x0F, 51);
  chip.write(0x0E, 0x09); // runs, by 8
  CHECK(chip.cycles_to_event() == 416);
  chip.run(415);
  CHECK((chip.peek(0x0E) & 0x20) == 0);
  CHECK(chip.read(0x0F) == 0);
  chip.run(1);
  CHECK(chip.wave(Mn1271::kTimerA));
  CHECK(chip.read(0x0F) == 51);
  CHECK(chip.read(0x0E) == 0x29); // and reading it clears the flag
  CHECK(chip.read(0x0E) == 0x09);
  chip.run(416 * 3);
  CHECK_FALSE(chip.wave(Mn1271::kTimerA));
}

TEST_CASE("MN1271: a long timer interrupts every tenth of a second in the JR-200", "[mn1271]") {
  Mn1271 chip;
  chip.write(0x17, 0x41);
  chip.write(0x18, 0x8A);
  chip.write(0x16, 0x4E);
  chip.write(0x1F, 0x10);
  CHECK(chip.cycles_to_event() == (0x418A + 1) * 8);
  chip.run(100);
  CHECK(chip.read(0x17) == 0x41);
  CHECK(chip.read(0x18) == 0x8A - 12);
  chip.run(chip.cycles_to_event());
  CHECK(chip.irq());
  CHECK(chip.read(0x1D) == 0x90);
  CHECK(chip.read(0x1C) == 0x80);
  CHECK(chip.read(0x16) == 0x6E);
  CHECK_FALSE(chip.irq());
  CHECK(chip.read(0x1D) == 0);
}

TEST_CASE("MN1271: the interrupt lines' edges", "[mn1271]") {
  Mn1271 chip;
  chip.write(0x1E, 0x01);
  chip.set_interrupt_input(0, false);
  CHECK(chip.irq());
  CHECK(chip.peek(0x09) == 0x60);
  CHECK(chip.read(0x1C) == 0x81);
  CHECK(chip.read(0x0A) == 0x01);
  CHECK(chip.read(0x0A) == 0x00);
  CHECK_FALSE(chip.irq());
  chip.set_interrupt_input(0, true);
  CHECK(chip.peek(0x0A) == 0x00);
  chip.write(0x08, 0x02); // line 1 detects a rising edge
  chip.set_interrupt_input(1, false);
  CHECK(chip.peek(0x0A) == 0x00);
  chip.set_interrupt_input(1, true);
  CHECK(chip.peek(0x0A) == 0x02);
}

TEST_CASE("MN1271: the transmitter sends the lowest bit first, inverted", "[mn1271]") {
  Mn1271 chip;
  CHECK(chip.serial_out());
  chip.write(0x0F, 9);
  chip.write(0x0E, 0x01);
  CHECK((chip.read(0x0C) & 0x20) != 0);
  chip.write(0x0D, 0x8D);
  CHECK((chip.read(0x0C) & 0x20) == 0);
  int sent = 0;
  for (int bit = 0; bit < 8; ++bit) {
    chip.run(20);
    CHECK((chip.read(0x0C) & 0x20) != 0); // the next byte may be written
    CHECK(((chip.read(0x0C) & 0x08) != 0) == (bit < 7));
    sent |= chip.serial_out() ? 0 : 1 << bit;
  }
  CHECK(sent == 0x8D);
}
