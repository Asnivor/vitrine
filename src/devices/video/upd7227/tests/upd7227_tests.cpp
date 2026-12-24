// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/upd7227/upd7227.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using vitrine::devices::Upd7227;

namespace {

void send(Upd7227& lcd, bool command, std::uint8_t value) {
  lcd.set_command(command);
  for (int bit = 0; bit < 8; ++bit) {
    lcd.clock(((value >> bit) & 1) != 0);
  }
}

// A byte read back, which comes with its high bit first.
std::uint8_t receive(Upd7227& lcd) {
  lcd.set_command(false);
  int value = 0;
  for (int bit = 0; bit < 8; ++bit) {
    lcd.clock(false);
    value = (value << 1) | (lcd.output() ? 1 : 0);
  }
  return static_cast<std::uint8_t>(value);
}

} // namespace

TEST_CASE("uPD7227: a byte is a column of eight dots, the top one in bit 0", "[upd7227]") {
  Upd7227 lcd;
  lcd.reset();
  send(lcd, true, 0x09); // not selected: nothing happens
  lcd.set_selected(true);
  send(lcd, true, 0x80 | 0x40 | 39); // the second bank, the last column
  send(lcd, false, 0x81);
  CHECK_FALSE(lcd.lit(39, 8)); // the display is still off
  send(lcd, true, 0x09);
  CHECK(lcd.lit(39, 8));
  CHECK(lcd.lit(39, 15));
  CHECK_FALSE(lcd.lit(39, 9));
  CHECK_FALSE(lcd.lit(39, 0));
  send(lcd, true, 0x08);
  CHECK_FALSE(lcd.lit(39, 8));
}

TEST_CASE("uPD7227: the modes, single bits and reading back", "[upd7227]") {
  Upd7227 lcd;
  lcd.reset();
  lcd.set_selected(true);
  const auto write = [&](std::uint8_t mode, std::uint8_t value) {
    send(lcd, true, mode);
    send(lcd, true, 0x80);
    send(lcd, false, value);
  };
  const auto read = [&] {
    send(lcd, true, 0x60);
    send(lcd, true, 0x80);
    return receive(lcd);
  };
  write(0x64, 0x3C);
  CHECK(read() == 0x3C);
  write(0x68, 0x81);
  CHECK(read() == 0xBD);
  write(0x6C, 0x0F);
  CHECK(read() == 0x0D);
  write(0x72, 0xFF);
  CHECK(read() == 0xF2);
  send(lcd, true, 0x80);
  send(lcd, true, 0x40); // sets bit 0
  send(lcd, true, 0x27); // clears bit 7
  CHECK(read() == 0x73);
}

TEST_CASE("uPD7227: a byte cut short by the select is dropped", "[upd7227]") {
  Upd7227 lcd;
  lcd.reset();
  lcd.set_selected(true);
  lcd.set_command(true);
  lcd.clock(true);
  lcd.set_selected(false);
  lcd.set_selected(true);
  send(lcd, true, 0x09);
  send(lcd, true, 0x80);
  send(lcd, false, 0x01);
  CHECK(lcd.lit(0, 0));
}
