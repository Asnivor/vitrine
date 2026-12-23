// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/saa5050/saa5050.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

namespace vitrine::devices {

namespace {

void feed(Saa5050& chip, std::uint8_t value, int count = 4) {
  for (int i = 0; i < count; ++i) {
    chip.byte(value, true);
  }
}

void at_raster(Saa5050& chip, int raster) {
  for (int i = 0; i < raster / 2; ++i) {
    chip.end_of_line();
  }
  chip.start_of_line();
}

} // namespace

TEST_CASE("SAA5050 printable character draws alpha font dots", "[saa5050]") {
  Saa5050 chip;
  at_raster(chip, 4);
  feed(chip, 0x41);

  const auto dots = chip.emit(false);
  CHECK(dots.fg == 7);
  CHECK(dots.bg == 0);
  CHECK(dots.bits != 0);

  Saa5050 space;
  at_raster(space, 4);
  feed(space, 0x20);
  CHECK(space.emit(false).bits == 0);
}

TEST_CASE("SAA5050 alphanumeric control changes foreground and draws controls as space", "[saa5050]") {
  Saa5050 chip;
  at_raster(chip, 4); // raster 0 is a character's blank top row
  chip.byte(0x02, true);
  feed(chip, 0x41);

  const auto dots = chip.emit(false);
  CHECK(dots.fg == 2);
  CHECK(dots.bits != 0);

  Saa5050 control;
  control.start_of_line();
  control.byte(0x01, true);
  feed(control, 0x20);
  const auto control_dots = control.emit(false);
  CHECK(control_dots.fg == 1);
  CHECK(control_dots.bg == 0);
  CHECK(control_dots.bits == 0);
}

TEST_CASE("SAA5050 graphics modes draw block graphics contiguously or separately", "[saa5050]") {
  Saa5050 contiguous;
  at_raster(contiguous, 2); // a raster inside the top blocks, clear of separated mode's gap rows
  contiguous.byte(0x11, true);
  contiguous.byte(0x19, true);
  feed(contiguous, 0x7F); // all six blocks (0x20 is the empty block)
  const auto contiguous_dots = contiguous.emit(false);
  CHECK(contiguous_dots.fg == 1);
  CHECK(contiguous_dots.bits != 0);

  Saa5050 separated;
  at_raster(separated, 2);
  separated.byte(0x11, true);
  separated.byte(0x1A, true);
  feed(separated, 0x7F);
  const auto separated_dots = separated.emit(false);
  CHECK(separated_dots.fg == 1);
  CHECK(separated_dots.bits != 0);
  CHECK(separated_dots.bits != contiguous_dots.bits);

  for (std::uint8_t code = 0x20; code <= 0x3F; ++code) {
    Saa5050 graphics;
    at_raster(graphics, 4);
    graphics.byte(0x11, true);
    graphics.byte(0x19, true);
    feed(graphics, code);
    CHECK(graphics.emit(false).fg == 1);
  }
  for (std::uint8_t code = 0x60; code <= 0x7F; ++code) {
    Saa5050 graphics;
    at_raster(graphics, 4);
    graphics.byte(0x11, true);
    graphics.byte(0x19, true);
    feed(graphics, code);
    CHECK(graphics.emit(false).fg == 1);
  }
}

TEST_CASE("SAA5050 double height uses top and bottom character halves", "[saa5050]") {
  // a raster of a double-height character shows the top half stretched: it differs from the normal-height raster
  const auto dots_at = [](int raster, bool double_height) {
    Saa5050 chip;
    at_raster(chip, raster);
    chip.byte(double_height ? 0x0D : 0x0C, true);
    feed(chip, 0x41);
    return chip.emit(false).bits;
  };
  const auto normal = dots_at(6, false);
  const auto top = dots_at(6, true);
  CHECK(normal != 0);
  CHECK(top != normal);
}

TEST_CASE("SAA5050 savestate round trip resumes output", "[saa5050]") {
  Saa5050 source;
  at_raster(source, 6);
  source.byte(0x02, true);
  feed(source, 0x41);

  std::vector<std::byte> state;
  auto writer = emu::StateArchive::writer(state);
  source.sync_state(writer);

  Saa5050 restored;
  restored.byte(0x20, true);
  auto reader = emu::StateArchive::reader(state);
  restored.sync_state(reader);

  for (int i = 0; i < 8; ++i) {
    REQUIRE(source.emit(false).bits == restored.emit(false).bits);
  }
  CHECK(source.emit(false).fg == restored.emit(false).fg);
  CHECK(source.emit(false).bg == restored.emit(false).bg);
}

TEST_CASE("SAA5050 draws another chip's characters from its own generator", "[saa5050]") {
  std::vector<std::uint8_t> characters(Saa5050::kCharacterBytes, 0);
  constexpr std::size_t kLetterA = ('A' - 0x20) * 10;
  characters[kLetterA + 3] = 0x10; // the leftmost dot of the fourth row
  Saa5050 chip(characters);
  at_raster(chip, 6);
  feed(chip, 'A');
  int lit = 0;
  for (int half = 0; half < 8; ++half) {
    const auto dots = chip.emit(false);
    lit |= dots.bits;
  }
  CHECK(lit == 0x0C); // the second of six dots, each two half-dots wide
}

} // namespace vitrine::devices
