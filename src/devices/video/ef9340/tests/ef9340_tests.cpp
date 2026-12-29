// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/ef9340/ef9340.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <vector>

using vitrine::devices::Ef9340;

namespace {

void order(Ef9340& chip, std::uint8_t code, std::uint8_t value) {
  chip.write(true, false, value);
  chip.write(true, true, code);
}
void put(Ef9340& chip, std::uint8_t attribute, std::uint8_t code) {
  chip.write(false, false, attribute);
  chip.write(false, true, code);
}

// Every character is a dot at the left.
Ef9340 make() {
  Ef9340 chip(std::vector<std::uint8_t>(Ef9340::kCharacterRom, 0x01));
  chip.reset();
  order(chip, 0xA0, 0x41); // 50 Hz, on
  order(chip, 0x80, 0x00); // writing, and on
  return chip;
}

using Line = std::array<std::uint8_t, Ef9340::kWidth>;
Line draw(Ef9340& chip, int wanted) {
  Line dots{};
  chip.begin_field();
  for (int line = 0; line <= wanted; ++line) {
    chip.draw_line(line, dots);
  }
  return dots;
}

} // namespace

TEST_CASE("EF9340: characters written one after another, and read back", "[ef9340]") {
  Ef9340 chip = make();
  order(chip, 0x00, 2); // the third row
  put(chip, 0x01, 0x41);
  put(chip, 0x02, 0x42);
  const Line dots = draw(chip, 10 + 2 * 10);
  CHECK(dots[0] == (1 | Ef9340::kSolid));
  CHECK(dots[1] == Ef9340::kSolid);
  CHECK(dots[8] == (2 | Ef9340::kSolid));

  order(chip, 0x80, 0x20); // reading
  order(chip, 0x00, 2);
  static_cast<void>(chip.read(false, true)); // which fetches the first
  CHECK(chip.read(false, false) == 0x01);
  CHECK(chip.read(false, true) == 0x41);
  CHECK(chip.read(false, true) == 0x42);
}

TEST_CASE("EF9340: every place of the display has memory of its own", "[ef9340]") {
  Ef9340 chip = make();
  for (std::uint8_t row = 0; row < 25; ++row) {
    order(chip, 0x00, row == 24 ? 31 : row);
    for (std::uint8_t column = 0; column < 40; ++column) {
      put(chip, row, static_cast<std::uint8_t>(column + 1));
    }
  }
  CHECK(std::ranges::count_if(chip.characters(), [](std::uint8_t code) { return code != 0; }) == 1000);
}

TEST_CASE("EF9340: wide and tall characters, inverse and the cursor", "[ef9340]") {
  Ef9340 chip = make();
  order(chip, 0x00, 0);
  put(chip, 0x27, 0x41); // two cells wide
  put(chip, 0x27, 0x41);
  put(chip, 0x47, 0x41); // inverse
  const Line wide = draw(chip, 10);
  CHECK(wide[0] == 15);
  CHECK(wide[1] == 15);
  CHECK(wide[2] == Ef9340::kSolid);
  CHECK(wide[8] == Ef9340::kSolid);
  CHECK(wide[16] == Ef9340::kSolid);
  CHECK(wide[17] == 15);

  std::vector<std::uint8_t> shapes(Ef9340::kCharacterRom, 0x00);
  shapes[0x41 * 10 + 5] = 0xFF;
  Ef9340 tall(shapes);
  tall.reset();
  order(tall, 0xA0, 0x41);
  order(tall, 0x00, 0);
  put(tall, 0x17, 0x41);
  order(tall, 0x00, 1);
  put(tall, 0x17, 0x41);
  CHECK(draw(tall, 10 + 5)[0] == Ef9340::kSolid);
  CHECK(draw(tall, 10 + 11)[0] == 15); // the sixth line of ten is the lower half's second and third
}

TEST_CASE("EF9340: shapes of its own, line by line", "[ef9340]") {
  Ef9340 chip = make();
  order(chip, 0x00, 0);
  put(chip, 0x07, 0xA5);
  order(chip, 0x00, 0);
  order(chip, 0x80, 0x80); // writing a shape's lines
  for (std::uint8_t line = 0; line < 10; ++line) {
    put(chip, static_cast<std::uint8_t>(0x10 + line), 0xFF);
  }
  order(chip, 0x80, 0xA0); // and reading them
  static_cast<void>(chip.read(false, true));
  for (std::uint8_t line = 0; line < 10; ++line) {
    CHECK(chip.read(false, false) == 0x10 + line);
    static_cast<void>(chip.read(false, true));
  }
}

TEST_CASE("EF9340: transparent in the boxes, off outside the display", "[ef9340]") {
  Ef9340 chip = make();
  order(chip, 0xA0, 0x43);
  const Line dots = draw(chip, 10);
  CHECK(std::ranges::count(dots, std::uint8_t{0}) == Ef9340::kWidth);
  order(chip, 0xA0, 0x40);
  CHECK(std::ranges::count(draw(chip, 10), std::uint8_t{0}) == Ef9340::kWidth);
}
