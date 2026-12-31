// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/saturn_vdp1/vdp1.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <vector>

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

TEST_CASE("Saturn's VDP1: lines that lie in the picture as a whole are drawn like all others", "[saturn_vdp1]") {
  // Drawn outside a window far from the shape, every dot is looked at by itself; without the window none is.
  constexpr std::uint16_t kOutsideWindow = 0x0600, kShaded = 4;
  const auto draw = [](std::uint16_t frame, std::uint16_t change, std::uint16_t command, std::uint16_t mode) {
    const auto chip = std::make_unique<SaturnVdp1>();
    chip->power_on();
    chip->write(0, frame);
    chip->write(2, change);
    put(*chip, 0x00, {9, 0, 0, 0, 0, 0, 0, 0, 0, 0, 319, 223});
    put(*chip, 0x20, {8, 0, 0, 0, 0, 0, 300, 200, 0, 0, 310, 210});
    put(*chip, 0x40, {10, 0, 0, 0, 0, 0, 100, 50});
    put(*chip, 0x60, {command, 0, mode, 0x8210, 0x100, 0x0820, 0, 0, 90, 13, 71, 80, 10, 61, 0x80});
    put(*chip, 0x80, {0x8000});
    put(*chip, 0x400, {0x8010, 0xC210, 0x801F, 0xFC00});
    for (unsigned at = 0; at < 0x800; at += 2) {
      chip->write_memory(0x800 + at, static_cast<std::uint16_t>(at * 0x1357 | 0x1111), 0xFFFF);
    }
    chip->write(4, 1);
    int rounds = 0;
    for (; rounds < 10000 && chip->drawing(); ++rounds) {
      chip->run(10);
    }
    std::vector<std::uint16_t> dots{static_cast<std::uint16_t>(rounds)};
    for (std::uint32_t at = 0; at < 0x40000; at += 2) {
      dots.push_back(chip->read_frame(at));
    }
    return dots;
  };
  for (const std::uint16_t frame : {0, 1, 3}) {
    for (const std::uint16_t change : {0, 8, 12}) {
      for (const std::uint16_t command : {2, 4, 5}) { // a sprite, a polygon, an outline
        for (const std::uint16_t mode : {0x00C0, 0x00C0 | kShaded}) {
          CAPTURE(frame, change, command, mode);
          const auto quick = draw(frame, change, command, mode);
          const bool same = quick == draw(frame, change, command, static_cast<std::uint16_t>(mode | kOutsideWindow));
          CHECK(same);
          CHECK(std::ranges::count_if(quick, [](std::uint16_t dot) { return dot != 0; }) > 100);
        }
      }
    }
  }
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

TEST_CASE("Saturn's VDP1: clears as much as the blank lines have time for", "[saturn_vdp1]") {
  const auto chip = std::make_unique<SaturnVdp1>();
  chip->power_on();
  constexpr SaturnVdp1::Screen kScreen{.wide = false, .double_density = false, .lines = 224};
  constexpr int kBlank = 38 * 1708; // an American television's, between pictures of 224 lines
  for (std::uint32_t at = 0; at < 0x40000; at += 2) {
    chip->write_frame(at, 0x1111, 0xFFFF);
  }
  chip->write(0x0A, 40 << 9 | 223); // all of 320 by 224 dots
  chip->write(0, 8);                // in the blank lines
  chip->write(2, 3);                // the buffers change places
  chip->end_blank(kScreen, kBlank);
  chip->write(2, 2);
  chip->begin_blank();
  chip->end_blank(kScreen, kBlank);
  const auto dot = [&](std::size_t x, std::size_t y) { return chip->shown()[y * 1024 + x * 2]; };
  constexpr std::size_t kLines = kBlank / 328;
  CHECK(kLines == 197);
  CHECK(dot(0, 0) == 0);
  CHECK(dot(319, 189) == 0); // "Mr. Bones" covers what comes after this
  CHECK(dot(319, kLines - 1) == 0);
  CHECK(dot(319, kLines) == 0x11);
  CHECK(dot(0, 223) == 0x11);
}
