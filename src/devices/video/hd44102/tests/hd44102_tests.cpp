// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/hd44102/hd44102.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::devices::Hd44102;

TEST_CASE("HD44102: a byte is a column of eight dots, the top one in bit 0", "[hd44102]") {
  Hd44102 lcd;
  lcd.reset();
  lcd.write_control(0x40 | 49); // page 1, the last column
  lcd.write_data(0x81);
  CHECK_FALSE(lcd.lit(49, 8)); // the display is still off
  lcd.write_control(0x39);
  CHECK(lcd.lit(49, 8));
  CHECK(lcd.lit(49, 15));
  CHECK_FALSE(lcd.lit(49, 9));
  lcd.write_data(0x01); // the address went round to the first column
  CHECK(lcd.lit(0, 8));
  lcd.write_control(0x7E); // page 1 at the top
  CHECK(lcd.lit(49, 0));
}

TEST_CASE("HD44102: a read is one behind, and the address can count down", "[hd44102]") {
  Hd44102 lcd;
  lcd.reset();
  lcd.write_control(0x00);
  lcd.write_data(0x11);
  lcd.write_data(0x22);
  lcd.write_control(0x3A);
  lcd.write_control(0x01);
  static_cast<void>(lcd.read_data());
  CHECK(lcd.read_data() == 0x22);
  CHECK(lcd.read_data() == 0x11);
  CHECK(lcd.read_status() == 0x20);
}
