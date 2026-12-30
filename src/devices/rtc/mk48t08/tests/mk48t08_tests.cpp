// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/rtc/mk48t08/mk48t08.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::devices::Mk48t08;

TEST_CASE("MK48T08 is a RAM with a clock at its end", "[mk48t08]") {
  Mk48t08 chip;
  chip.set_time(1991, 12, 31, 3, 23, 59, 58);
  chip.write(0x1FF7, 0xA5);
  chip.tick();
  CHECK(chip.read(0x1FF9) == 0x59);
  chip.tick();
  CHECK(chip.read(0x1FF7) == 0xA5);
  CHECK(chip.read(0x1FF9) == 0);
  CHECK(chip.read(0x1FFA) == 0);
  CHECK(chip.read(0x1FFB) == 0);
  CHECK(chip.read(0x1FFC) == 4);
  CHECK(chip.read(0x1FFD) == 1);
  CHECK(chip.read(0x1FFE) == 1);
  CHECK(chip.read(0x1FFF) == 0x92);
}

TEST_CASE("MK48T08 knows the leap years", "[mk48t08]") {
  Mk48t08 chip;
  chip.set_time(1992, 2, 28, 6, 23, 59, 59);
  chip.tick();
  CHECK(chip.read(0x1FFD) == 0x29);
  chip.set_time(1993, 2, 28, 1, 23, 59, 59);
  chip.tick();
  CHECK(chip.read(0x1FFD) == 1);
  CHECK(chip.read(0x1FFE) == 3);
}

TEST_CASE("MK48T08 stands still while it is read, and takes the time that is written", "[mk48t08]") {
  Mk48t08 chip;
  chip.set_time(1991, 12, 3, 3, 10, 20, 30);
  chip.write(0x1FF8, 0x40);
  chip.tick();
  CHECK(chip.read(0x1FF9) == 0x30);
  chip.write(0x1FF8, 0);
  CHECK(chip.read(0x1FF9) == 0x31); // it went on behind the registers
  chip.write(0x1FF8, 0x80);
  chip.write(0x1FF9, 0x05);
  chip.write(0x1FFB, 0x17);
  chip.tick();
  CHECK(chip.read(0x1FF9) == 0x05);
  chip.write(0x1FF8, 0);
  chip.tick();
  CHECK(chip.read(0x1FF9) == 0x06);
  CHECK(chip.read(0x1FFB) == 0x17);
  chip.write(0x1FF8, 0x80);
  chip.write(0x1FF9, 0x85); // stopped
  chip.write(0x1FF8, 0);
  chip.tick();
  CHECK(chip.read(0x1FF9) == 0x85);
}
