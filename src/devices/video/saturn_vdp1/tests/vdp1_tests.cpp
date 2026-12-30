// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/saturn_vdp1/vdp1.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <initializer_list>
#include <memory>

using vitrine::devices::SaturnVdp1;

namespace {

void put(SaturnVdp1& chip, std::uint32_t at, std::initializer_list<std::uint16_t> words) {
  for (const std::uint16_t word : words) {
    chip.write_memory(at, word, 0xFFFF);
    at += 2;
  }
}

} // namespace

TEST_CASE("Saturn's VDP1: draws a polygon from its list", "[saturn_vdp1]") {
  const auto chip = std::make_unique<SaturnVdp1>();
  chip->power_on();
  put(*chip, 0x00, {9, 0, 0, 0, 0, 0, 0, 0, 0, 0, 319, 223});               // the screen's size
  put(*chip, 0x20, {10, 0, 0, 0, 0, 0, 100, 50});                           // the middle
  put(*chip, 0x40, {4, 0, 0xC0, 0x801F, 0, 0, 0, 0, 20, 0, 20, 10, 0, 10}); // a rectangle of red
  put(*chip, 0x60, {0x8000});
  chip->write(4, 1);
  CHECK(chip->drawing());
  for (int round = 0; round < 1000 && chip->drawing(); ++round) {
    chip->run(100);
  }
  CHECK(chip->take_end());
  CHECK_FALSE(chip->take_end());
  const auto dot = [&](std::uint32_t x, std::uint32_t y) { return chip->read_frame(y * 1024 + x * 2); };
  CHECK(dot(100, 50) == 0x801F);
  CHECK(dot(110, 55) == 0x801F);
  CHECK(dot(120, 60) == 0x801F);
  CHECK(dot(99, 50) == 0);
  CHECK(dot(121, 55) == 0);
  CHECK(dot(110, 61) == 0);
}

TEST_CASE("Saturn's VDP1: how long a list takes", "[saturn_vdp1]") {
  const auto clocks = [](std::uint16_t mode, std::uint16_t left, int held = 0) {
    const auto chip = std::make_unique<SaturnVdp1>();
    chip->power_on();
    put(*chip, 0x00, {9, 0, 0, 0, 0, 0, 0, 0, 0, 0, 319, 223});
    put(*chip, 0x20, {10, 0, 0, 0, 0, 0, left, 50});
    put(*chip, 0x40, {4, 0, mode, 0x801F, 0, 0, 0, 0, 20, 0, 20, 10, 0, 10});
    put(*chip, 0x60, {0x8000});
    chip->write(4, 1);
    int taken = 0;
    for (; chip->drawing(); ++taken) {
      chip->run(1);
      if (taken == 100) {
        chip->hold(held);
      }
    }
    chip->hold(held); // which is nothing to it now
    return taken;
  };
  // The last command begins once all before it are done: three of them, and 11 lines of 21 dots.
  constexpr int kBefore = 3 * 16 + 1, kLines = 11 * 12, kDots = 11 * 21;
  CHECK(clocks(0xC0, 100) == kBefore + kLines + kDots + kDots * 48 / 256);
  CHECK(clocks(0xC1, 100) == kBefore + kLines + kDots * 6 + kDots * 6 * 48 / 256); // reads what is there
  CHECK(clocks(0xC0, 400) == kBefore + kLines + 11);                               // off the screen
  CHECK(clocks(0xC0, 100, 25) == clocks(0xC0, 100) + 25);                          // a processor had the memory
}
