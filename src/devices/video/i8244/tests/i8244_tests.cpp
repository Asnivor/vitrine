// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/i8244/i8244.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>

using vitrine::devices::I8244;

namespace {

constexpr std::uint8_t kControl = 0xA0;
constexpr std::uint8_t kStatus = 0xA1;
constexpr std::uint8_t kCollision = 0xA2;
constexpr std::uint8_t kObjects = 0x20;
constexpr std::uint8_t kGrid = 0x08;

// Runs until the beam is at a dot of a line.
void run_to(I8244& chip, int line, int dot) {
  for (int turns = 0; turns < 2; ++turns) {
    for (int step = 0; step < chip.frame_lines() * chip.line_dots(); ++step) {
      const I8244::Span span = chip.run(1);
      if (span.line == line && span.from == dot) {
        return;
      }
    }
  }
  FAIL("the beam never comes there");
}
void run_line(I8244& chip, int line) { run_to(chip, line, I8244::kWidth); }

auto lit(const I8244& chip) {
  return std::ranges::count_if(chip.line(), [](std::uint8_t colour) { return colour != 0; });
}

// The whole of character 2Fh, a block, at a place.
void put_block(I8244& chip, std::uint8_t at, int y, int x, std::uint8_t colour) {
  const int address = 0x2F * 8 - y / 2;
  chip.write(at, static_cast<std::uint8_t>(y));
  chip.write(static_cast<std::uint8_t>(at + 1), static_cast<std::uint8_t>(x));
  chip.write(static_cast<std::uint8_t>(at + 2), static_cast<std::uint8_t>(address & 0xFF));
  chip.write(static_cast<std::uint8_t>(at + 3), static_cast<std::uint8_t>((address >> 8 & 1) | colour << 1));
}

} // namespace

TEST_CASE("8244: lines and pictures of both kinds, and an interrupt for each", "[i8244]") {
  for (const auto kind : {I8244::Kind::Ntsc, I8244::Kind::Pal}) {
    I8244 chip(kind);
    CHECK(chip.line_dots() == (kind == I8244::Kind::Pal ? 456 : 455));
    CHECK(chip.frame_lines() == (kind == I8244::Kind::Pal ? 313 : 263));
    run_to(chip, 242, 364);
    CHECK(chip.interrupt());
    CHECK(chip.blanking());
    CHECK((chip.peek(kStatus) & 0x08) != 0);
    CHECK((chip.read(kStatus) & 0x08) != 0);
    CHECK_FALSE(chip.interrupt());
    CHECK((chip.read(kStatus) & 0x08) == 0);
    run_to(chip, 10, 100);
    CHECK_FALSE(chip.blanking());
    run_to(chip, 10, 400);
    CHECK(chip.blanking());
    const I8244::Span span = chip.run(1000); // to the line's end and no further
    CHECK(span.to == chip.line_dots());
  }
}

TEST_CASE("8244: a character for its seven rows, and a sprite in every size", "[i8244]") {
  I8244 chip(I8244::Kind::Pal);
  put_block(chip, 0x10, 40, 20, 1);
  for (std::uint8_t row = 0; row < 8; ++row) {
    chip.write(static_cast<std::uint8_t>(0x80 + row), 0x81);
  }
  chip.write(0x00, 80);
  chip.write(0x01, 60);
  chip.write(0x02, 0x38);
  chip.write(kControl, kObjects);
  run_line(chip, 39);
  CHECK(lit(chip) == 0);
  run_line(chip, 40);
  CHECK(lit(chip) == 16);
  CHECK(chip.line()[(20 + 5) * 2] == 9); // bright red
  run_line(chip, 53);
  CHECK(lit(chip) == 16);
  run_line(chip, 54);
  CHECK(lit(chip) == 0);
  run_line(chip, 80);
  CHECK(lit(chip) == 4); // two dots, twice as wide
  CHECK(chip.line()[(60 + 5) * 2] == 15);
  CHECK(chip.line()[(60 + 5) * 2 + 14] == 15);
  run_line(chip, 95);
  CHECK(lit(chip) == 4);
  run_line(chip, 96);
  CHECK(lit(chip) == 0);
  chip.write(kControl, 0);
  chip.write(0x02, 0x3C); // doubled
  chip.write(kControl, kObjects);
  run_line(chip, 80);
  CHECK(lit(chip) == 8);
  run_line(chip, 111);
  CHECK(lit(chip) == 8);
  run_line(chip, 112);
  CHECK(lit(chip) == 0);
}

TEST_CASE("8244: the grid's three parts, and its wide bars", "[i8244]") {
  I8244 chip(I8244::Kind::Pal);
  chip.write(0xA3, 0x02);
  chip.write(0xC0, 0x01);
  chip.write(0xE1, 0x01);
  chip.write(kControl, kGrid);
  run_line(chip, 24);
  CHECK(lit(chip) == 32 + 4); // the row's first part ends where the column begins
  run_line(chip, 27);
  CHECK(lit(chip) == 4);
  CHECK(chip.line()[26 + 32] == 2);
  chip.write(kControl, kGrid | 0x40);
  run_line(chip, 48);
  CHECK(lit(chip) == 10 * 4);
  chip.write(kControl, kGrid | 0x80);
  run_line(chip, 40);
  CHECK(lit(chip) == 32);
}

TEST_CASE("8244: its registers are out of reach while it uses them", "[i8244]") {
  I8244 chip(I8244::Kind::Ntsc);
  chip.write(0x10, 0x35);
  CHECK(chip.read(0x10) == 0x34); // even lines only
  chip.write(kControl, kObjects);
  chip.write(0x10, 0x50);
  CHECK(chip.read(0x10) == 0);
  chip.write(kControl, 0);
  CHECK(chip.read(0x10) == 0x34);
  chip.write(0x4C, 0x42); // a group has one place
  CHECK(chip.read(0x40) == 0x42);
}

TEST_CASE("8244: what touches what", "[i8244]") {
  I8244 chip(I8244::Kind::Pal);
  put_block(chip, 0x10, 40, 20, 1);
  for (std::uint8_t row = 0; row < 8; ++row) {
    chip.write(static_cast<std::uint8_t>(0x88 + row), 0xFF);
  }
  chip.write(0x04, 42); // the second sprite
  chip.write(0x05, 24);
  chip.write(kCollision, 0x02);
  chip.write(kControl, kObjects);
  run_line(chip, 100);
  CHECK((chip.read(kCollision) & 0x80) != 0);
  run_line(chip, 200);
  CHECK(chip.read(kCollision) == 0);
  chip.write(kControl, 0);
  chip.write(0x05, 60);
  chip.write(kControl, kObjects);
  run_line(chip, 100);
  CHECK((chip.read(kCollision) & 0x80) == 0);
}

TEST_CASE("8244: the beam's place, running and held", "[i8244]") {
  I8244 chip(I8244::Kind::Pal);
  chip.write(kControl, 0x02);
  run_to(chip, 100, 199);
  CHECK(chip.read(0xA4) == 100);
  CHECK(chip.read(0xA5) == 100);
  chip.write(kControl, 0);
  run_to(chip, 150, 10);
  CHECK(chip.read(0xA4) == 100);
  CHECK(chip.read(0xA5) == 100);
}

TEST_CASE("8244: the sound's ring turns, and interrupts when it has gone round", "[i8244]") {
  I8244 chip(I8244::Kind::Ntsc);
  chip.write(0xA7, 0xFF);
  chip.write(0xA8, 0xF0);
  chip.write(0xA9, 0x00);
  chip.write(0xAA, 0xAF); // on, fast, at its loudest
  int changes = 0;
  int before = chip.sound();
  for (int line = 0; line < 4 * 24 * 10; ++line) {
    run_line(chip, (line + 1) % chip.frame_lines());
    changes += chip.sound() != before ? 1 : 0;
    before = chip.sound();
  }
  CHECK(changes >= 19);
  CHECK(changes <= 21);
  chip.write(kControl, 0x04);
  static_cast<void>(chip.read(kStatus));
  for (int line = 0; line < 4 * 25; ++line) {
    run_line(chip, (line + 1) % chip.frame_lines());
  }
  CHECK((chip.read(kStatus) & 0x04) != 0);
}
