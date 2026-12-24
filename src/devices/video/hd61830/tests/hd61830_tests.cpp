// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/hd61830/hd61830.h"

#include <catch2/catch_test_macros.hpp>

#include <initializer_list>
#include <utility>

using vitrine::devices::Hd61830;

namespace {
void instruct(Hd61830& lcd, std::initializer_list<std::pair<int, int>> commands) {
  for (const auto& [instruction, value] : commands) {
    lcd.write_instruction(static_cast<std::uint8_t>(instruction));
    lcd.write_data(static_cast<std::uint8_t>(value));
  }
}
} // namespace

TEST_CASE("HD61830: graphics, the leftmost dot in bit 0", "[hd61830]") {
  Hd61830 lcd;
  lcd.reset();
  // On, graphic; eight dots a byte; 30 bytes a row; from address 30; write there
  instruct(lcd, {{0, 0x32}, {1, 7}, {2, 29}, {8, 30}, {9, 0}, {10, 30}, {11, 0}, {12, 0x81}});
  CHECK(lcd.lit(0, 0));
  CHECK_FALSE(lcd.lit(1, 0));
  CHECK(lcd.lit(7, 0));
  instruct(lcd, {{8, 0}});
  CHECK(lcd.lit(7, 1));
  instruct(lcd, {{0, 0x12}});
  CHECK_FALSE(lcd.lit(7, 1));
}

TEST_CASE("HD61830: single dots, a read one behind, and the cursor's carry", "[hd61830]") {
  Hd61830 lcd;
  lcd.reset();
  instruct(lcd, {{10, 0xFF}, {11, 0}, {15, 3}, {10, 0xFF}});
  CHECK(lcd.read_data() == 0);
  CHECK(lcd.read_data() == 0); // the cursor had gone on to 0100, whose high byte the write kept
  instruct(lcd, {{10, 0xFF}, {11, 0}});
  static_cast<void>(lcd.read_data());
  CHECK(lcd.read_data() == 0x08);
  instruct(lcd, {{10, 0x80}, {11, 0}, {10, 0x00}, {12, 0x55}, {10, 0x00}, {11, 1}});
  static_cast<void>(lcd.read_data());
  CHECK(lcd.read_data() == 0x55);
}
