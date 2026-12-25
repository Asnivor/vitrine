// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/ins8154/ins8154.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::devices::Ins8154;

TEST_CASE("INS8154: a port reads its latch on the outputs and the pins on the inputs", "[ins8154]") {
  Ins8154 chip;
  chip.reset();
  chip.port_a_in = 0xA5;
  CHECK(chip.read(0x20) == 0xA5);  // all inputs after a reset
  chip.write(0x22, 0x0F);
  chip.write(0x20, 0x03);
  CHECK(chip.read(0x20) == 0xA3);
  CHECK(chip.port_a() == 0xA3);
  chip.reset();
  CHECK(chip.read(0x20) == 0xA5);
}

TEST_CASE("INS8154: single bits are set, cleared and read on data bit 7", "[ins8154]") {
  Ins8154 chip;
  chip.reset();
  chip.write(0x23, 0xFF);
  chip.write(0x18 + 5, 0x00);  // set B5, whatever the data
  CHECK(chip.port_b() == 0x20);
  CHECK(chip.read(0x08 + 5) == 0x80);
  CHECK(chip.read(0x18 + 5) == 0x80);
  CHECK(chip.read(0x08 + 4) == 0x00);
  chip.write(0x08 + 5, 0xFF);  // clear it
  CHECK(chip.port_b() == 0x00);
  chip.port_a_in = 0x80;
  CHECK(chip.read(0x07) == 0x80);
}

TEST_CASE("INS8154: the RAM is apart from the ports and lives through a reset", "[ins8154]") {
  Ins8154 chip;
  chip.fill_ram(0);
  chip.write_ram(0x20, 0x42);
  chip.write(0x20, 0x99);
  chip.reset();
  CHECK(chip.read_ram(0x20) == 0x42);
  CHECK(chip.read_ram(0x7F) == 0x00);
}
