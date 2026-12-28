// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/msx_mouse/msx_mouse.h"

#include <catch2/catch_test_macros.hpp>

#include <utility>

namespace vitrine::devices {
namespace {

constexpr std::int64_t kClock = 3'579'545;

// As a program reads it: pin 8 up, down, up and down, with the half byte read after each.
std::pair<int, int> read(MsxMouse& mouse, std::int64_t& clock) {
  int value = 0;
  for (const bool high : {true, false, true, false}) {
    mouse.set_strobe(high, clock += 200);
    value = (value << 4) | (mouse.pins() & 0x0F);
  }
  clock += kClock / 50;
  return {static_cast<std::int8_t>(value >> 8), static_cast<std::int8_t>(value & 0xFF)};
}

} // namespace

TEST_CASE("The MSX's mouse gives its two counts in half bytes", "[msx_mouse]") {
  MsxMouse mouse(kClock);
  std::int64_t clock = 0;
  mouse.move(5, -20, false, false);
  CHECK(read(mouse, clock) == std::pair{-5, 20});
  CHECK(read(mouse, clock) == std::pair{0, 0});

  mouse.move(200, 0, false, false); // more than a byte holds: the rest comes next
  CHECK(read(mouse, clock) == std::pair{-127, 0});
  CHECK(read(mouse, clock) == std::pair{-73, 0});
}

TEST_CASE("The MSX mouse's buttons are the port's triggers", "[msx_mouse]") {
  MsxMouse mouse(kClock);
  CHECK((mouse.pins() & 0x30) == 0x30);
  mouse.move(0, 0, true, false);
  CHECK((mouse.pins() & 0x30) == 0x20);
  mouse.move(0, 0, false, true);
  CHECK((mouse.pins() & 0x30) == 0x10);
}

TEST_CASE("The MSX's mouse starts again after a program that stopped halfway", "[msx_mouse]") {
  MsxMouse mouse(kClock);
  std::int64_t clock = kClock;
  mouse.set_strobe(true, clock);
  mouse.set_strobe(false, clock += 200);
  mouse.set_strobe(true, clock += 200); // the third half byte, and then nothing
  mouse.set_strobe(false, clock += kClock / 50);
  mouse.move(-3, 7, false, false);
  CHECK(read(mouse, clock) == std::pair{3, -7});
}

} // namespace vitrine::devices
