// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/vdc8563/vdc8563.h"

#include <catch2/catch_test_macros.hpp>

#include <memory>

using vitrine::devices::Vdc8563;

TEST_CASE("VDC block transfer updates ready and wraps 16 KB video memory", "[vdc8563][c128]") {
  Vdc8563 chip(false, false);
  auto reg = [&](std::uint8_t r, std::uint8_t v) {
    chip.select(r);
    chip.write(v);
  };
  reg(18, 0x3f);
  reg(19, 0xff);
  reg(31, 0x65);
  CHECK((chip.status() & 0x80) == 0);
  chip.tick(8);
  reg(30, 2);
  chip.tick(15);
  CHECK((chip.status() & 0x80) == 0);
  chip.tick(1);
  CHECK((chip.status() & 0x80) != 0);
  CHECK(chip.ram()[0x3fff] == 0x65);
  CHECK(chip.ram()[0] == 0x65);
  CHECK(chip.ram()[1] == 0x65);

  reg(18, 0);
  reg(19, 0x30);
  reg(32, 0x3f);
  reg(33, 0xff);
  reg(24, 0x80);
  chip.ram()[0] = 0x23;
  reg(30, 2);
  chip.tick(16);
  CHECK(chip.ram()[0x30] == 0x65);
  CHECK(chip.ram()[0x31] == 0x23);
}

TEST_CASE("VDC renders text from character RAM and switches to bitmap data", "[vdc8563][c128]") {
  Vdc8563 chip(true, true);
  auto reg = [&](std::uint8_t r, std::uint8_t v) {
    chip.select(r);
    chip.write(v);
  };
  reg(1, 1);
  reg(6, 1);
  reg(10, 0x20);
  reg(20, 4);
  reg(22, 0x77);
  reg(25, 0x47);
  reg(26, 1);
  reg(28, 0x30);
  chip.ram()[0] = 1;
  chip.ram()[0x400] = 9;
  chip.ram()[0x2010] = 0x80;
  auto picture = std::make_unique<Vdc8563::Frame>();
  chip.draw(*picture);
  constexpr int top_left = 127 * Vdc8563::kWidth + 356;
  CHECK((*picture)[top_left] == 0xffff5555);
  CHECK((*picture)[top_left + 1] == 0xff555555);
  reg(25, 0x87);
  reg(26, 0xf1);
  chip.ram()[0] = 0x40;
  chip.draw(*picture);
  CHECK((*picture)[top_left] == 0xff555555);
  CHECK((*picture)[top_left + 1] == 0xffffffff);
  CHECK((chip.status() & 7) == 2);
}
