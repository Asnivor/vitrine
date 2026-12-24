// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/hd44780/hd44780.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace {

using vitrine::devices::Hd44780;

// Two lines, eight bits, display on, and a font whose rows are the codes.
Hd44780 display() {
  Hd44780 lcd(1'000'000);
  std::vector<std::uint8_t> font(Hd44780::kFontSize);
  for (std::size_t at = 0; at < font.size(); ++at) {
    font[at] = static_cast<std::uint8_t>((at / 16) & 0x1F);
  }
  lcd.set_font(font);
  lcd.write(false, 0x38);
  lcd.write(false, 0x0C);
  return lcd;
}

} // namespace

TEST_CASE("HD44780: text goes on two lines", "[hd44780]") {
  auto lcd = display();
  lcd.write(false, 0x80 | 0x27);
  lcd.write(true, 'A');
  CHECK((lcd.status() & 0x7F) == 0x40); // on to the second line
  lcd.write(true, 'B');
  CHECK(lcd.dots(0, 39, 0) == ('A' & 0x1F));
  CHECK(lcd.dots(1, 0, 0) == ('B' & 0x1F));
  CHECK(lcd.dots(1, 1, 0) == 0); // a space
  lcd.write(false, 0x18 | 0x04); // the display shifts
  CHECK(lcd.dots(0, 38, 0) == ('A' & 0x1F));
}

TEST_CASE("HD44780: it is busy for a while, longer to clear", "[hd44780]") {
  auto lcd = display();
  lcd.advance(100);
  CHECK((lcd.status() & 0x80) == 0);
  lcd.write(false, 0x01);
  lcd.advance(1500);
  CHECK((lcd.status() & 0x80) != 0);
  lcd.advance(20);
  CHECK((lcd.status() & 0x80) == 0);
}

TEST_CASE("HD44780: characters of the program's own, and the cursor", "[hd44780]") {
  auto lcd = display();
  lcd.write(false, 0x40 | 8);
  lcd.write(true, 0x15);
  lcd.write(false, 0x80);
  lcd.write(true, 1);
  CHECK(lcd.dots(0, 0, 0) == 0x15);
  lcd.write(false, 0x0E);
  CHECK(lcd.dots(0, 1, 7) == 0x1F);
  CHECK(lcd.dots(0, 1, 6) == 0);
  lcd.write(false, 0x08);
  CHECK(lcd.dots(0, 0, 0) == 0);
}

TEST_CASE("HD44780: a four-bit bus takes two halves", "[hd44780]") {
  auto lcd = display();
  lcd.write(false, 0x28);
  lcd.write(true, 0x50);
  lcd.write(true, 0x30); // &53
  CHECK(lcd.dots(0, 0, 0) == 0x13);
  lcd.write(false, 0x80);
  lcd.write(false, 0x00);
  CHECK(lcd.read(true) == 0x50);
  CHECK(lcd.read(true) == 0x30);
}

TEST_CASE("HD44780: the font must be whole", "[hd44780]") {
  Hd44780 lcd(1'000'000);
  CHECK_THROWS_AS(lcd.set_font({1, 2, 3}), std::runtime_error);
}
