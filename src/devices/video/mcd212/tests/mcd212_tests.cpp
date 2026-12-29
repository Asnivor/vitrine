// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The CD-i's video chip by itself: its lists, its codings and how the planes are laid over each other. The players' own
// test ROM is in tests/roms/cdi.

#include "devices/video/mcd212/mcd212.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <vector>

using vitrine::devices::Mcd212;

namespace {

constexpr std::uint32_t kPicture = 0x1000;  // where the first plane's dots are, and in the second one the second's
constexpr std::uint32_t kLineList = 0x0800; // 64 bytes for each line

struct Bench {
  std::vector<std::uint8_t> first = std::vector<std::uint8_t>(Mcd212::kPlaneSize);
  std::vector<std::uint8_t> second = std::vector<std::uint8_t>(Mcd212::kPlaneSize);
  std::unique_ptr<Mcd212> chip = std::make_unique<Mcd212>(Mcd212::Plane(first), Mcd212::Plane(second));

  static void put(std::vector<std::uint8_t>& memory, std::uint32_t address, std::initializer_list<std::uint32_t> list) {
    for (const std::uint32_t code : list) {
      for (int shift = 24; shift >= 0; shift -= 8) {
        memory[address++] = static_cast<std::uint8_t>(code >> shift);
      }
    }
  }
  // Both planes' lists before a picture: from 404h in every second one.
  void lists(std::initializer_list<std::uint32_t> of_first, std::initializer_list<std::uint32_t> of_second) {
    put(first, 0x400, {0x10000000});
    put(first, 0x404, of_first);
    put(second, 0x400, {0x10000000});
    put(second, 0x404, of_second);
  }
  // The display on, and the lists as they are asked for: 2 before the pictures, 3 after each line as well.
  void on(unsigned which = 2) {
    chip->write(0x12, static_cast<std::uint16_t>(0xC000 | which << 8), 0xFFFF);
    chip->write(0x02, static_cast<std::uint16_t>(which << 8), 0xFFFF);
  }
  void draw() {
    for (int line = 0; line < chip->lines(); ++line) {
      chip->begin_line(line);
      chip->end_line(line);
    }
  }
  [[nodiscard]] std::uint32_t dot(std::size_t x, std::size_t y) const {
    return chip->picture()[y * 2 * Mcd212::kWidth + x];
  }
};

constexpr std::uint32_t kStart = 0x50000000 | kPicture; // the last command: where the dots are
constexpr std::uint32_t kFullWeight = 0x3F;
// The 7-bit coding in both planes, the second one behind and hidden, both at their full weight.
constexpr std::uint32_t kCoding = 0xC0000303;
constexpr std::uint32_t kOnlyFirst = 0xC1800008; // the first never transparent, the second always

} // namespace

TEST_CASE("MCD212 colours: the full range out of 16 to 235, and a backdrop", "[mcd212]") {
  Bench bench;
  bench.lists({kCoding, 0xC1000000, 0xD8000009, kStart}, {kStart}); // both planes transparent
  bench.on();
  bench.draw();
  CHECK(bench.dot(0, 0) == 0xFF0000F9);
  CHECK(bench.dot(767, 279) == 0xFF0000F9);
}

TEST_CASE("MCD212 dots through the colour table, each two wide", "[mcd212]") {
  Bench bench;
  bench.first[kPicture] = 1;
  bench.first[kPicture + 1] = 2;
  bench.first[kPicture + 384] = 2; // the next line
  bench.lists({kCoding, kOnlyFirst, 0xDB000000 | kFullWeight, 0xC3000000, 0x81FCFCFC, 0x82FC0000, 0x80101010, kStart},
              {kStart});
  bench.on();
  bench.draw();
  CHECK(bench.dot(0, 0) == bench.dot(1, 0));
  CHECK((bench.dot(0, 0) & 0xFF) > 0xF0);
  CHECK((bench.dot(2, 0) >> 16 & 0xFF) > 0xF0);
  CHECK((bench.dot(2, 0) & 0xFFFF) == 0);
  CHECK(bench.dot(4, 0) == 0xFF000000);
  CHECK(bench.dot(0, 1) == bench.dot(2, 0));
}

TEST_CASE("MCD212 runs: a count, or to the line's end", "[mcd212]") {
  Bench bench;
  const std::vector<std::uint8_t> dots = {0x81, 3, 0x82, 0, 0x82, 0};
  std::copy(dots.begin(), dots.end(), bench.first.begin() + kPicture);
  bench.lists({kCoding, kOnlyFirst, 0xDB000000 | kFullWeight, 0xC3000000, 0x81FCFCFC, 0x82FC0000, 0x78000002, kStart},
              {kStart});
  bench.on();
  bench.draw();
  CHECK(bench.dot(5, 0) == bench.dot(0, 0));
  CHECK(bench.dot(6, 0) != bench.dot(0, 0));
  CHECK(bench.dot(767, 0) == bench.dot(6, 0));
  CHECK(bench.dot(0, 1) == bench.dot(6, 0));
}

TEST_CASE("MCD212 delta coding: a grey that gets brighter", "[mcd212]") {
  Bench bench;
  bench.first[kPicture] = 0x04;     // the brightness: 16 more
  bench.first[kPicture + 1] = 0x04; // and again
  bench.lists({0xC0000305, kOnlyFirst, 0xDB000000 | kFullWeight, 0xCA108080, kStart}, {kStart});
  bench.on();
  bench.draw();
  const std::uint32_t first = bench.dot(0, 0) & 0xFF;
  const std::uint32_t second = bench.dot(2, 0) & 0xFF;
  CHECK(first > 0);
  CHECK(second > first);
  CHECK((bench.dot(2, 0) >> 8 & 0xFF) == second);
  CHECK(bench.dot(100, 0) == bench.dot(2, 0));
}

TEST_CASE("MCD212 transparency by a colour lets the plane behind through", "[mcd212]") {
  Bench bench;
  bench.first[kPicture + 1] = 1;
  std::fill_n(bench.second.begin() + kPicture, 384, std::uint8_t{1});
  bench.lists({kCoding, 0xC1800801, 0xC2000000, 0xDB000000 | kFullWeight, 0xC4000000, 0x80000000, 0x81FCFCFC, kStart},
              {0xC3000000, 0x8100FC00, 0xDC000000 | kFullWeight, kStart});
  bench.on();
  bench.draw();
  CHECK((bench.dot(0, 0) >> 8 & 0xFF) > 0xF0); // green from behind
  CHECK((bench.dot(0, 0) & 0xFF) == 0);
  CHECK((bench.dot(2, 0) & 0xFF) > 0xF0); // white in front
}

TEST_CASE("MCD212 mattes begin and end at a dot", "[mcd212]") {
  Bench bench;
  std::fill_n(bench.first.begin() + kPicture, 384, std::uint8_t{1});
  // transparent where the first matte is set, from dot 100 to 200
  bench.lists({kCoding, 0xC1000003, 0xD8000000, 0xDB000000 | kFullWeight, 0x81FCFCFC, 0xD0900064, 0xD18000C8,
               0xD2000000, kStart},
              {kStart});
  bench.on();
  bench.draw();
  CHECK((bench.dot(99, 0) & 0xFF) > 0xF0);
  CHECK((bench.dot(100, 0) & 0xFF) < 0x80);
  CHECK((bench.dot(199, 0) & 0xFF) < 0x80);
  CHECK((bench.dot(200, 0) & 0xFF) > 0xF0);
}

TEST_CASE("MCD212 list after a line changes the next, and asks for an interrupt", "[mcd212]") {
  Bench bench;
  std::fill_n(bench.first.begin() + kPicture, 384 * 4, std::uint8_t{1});
  bench.lists({0x20000000 | kLineList, kCoding, kOnlyFirst, 0xDB000000 | kFullWeight, 0x81FCFCFC, kStart}, {kStart});
  Bench::put(bench.first, kLineList, {0x81FC0000, 0x60000000, 0x00000000});
  bench.on(3);
  CHECK_FALSE(bench.chip->interrupt());
  bench.draw();
  CHECK((bench.dot(0, 0) & 0xFF) > 0xF0);
  CHECK((bench.dot(0, 1) & 0xFFFF) == 0);
  CHECK(bench.chip->interrupt());
  CHECK((bench.chip->read(0) & 4) != 0);
  CHECK_FALSE(bench.chip->interrupt()); // reading takes it away
}

TEST_CASE("MCD212 cursor over everything", "[mcd212]") {
  Bench bench;
  bench.lists({kCoding, 0xC1000000, 0xD8000000, 0xCD005014, 0xCE80800F, 0xCF008001, kStart}, {kStart});
  bench.on();
  bench.draw();
  CHECK(bench.dot(20, 5) == 0xFFF9F9F9);
  CHECK(bench.dot(21, 5) != 0xFFF9F9F9);
  CHECK(bench.dot(35, 5) == 0xFFF9F9F9);
  CHECK(bench.dot(20, 6) != 0xFFF9F9F9);
}

TEST_CASE("MCD212 American picture has fewer lines", "[mcd212]") {
  Bench bench;
  CHECK(bench.chip->lines() == 312);
  CHECK(bench.chip->height() == 280);
  bench.chip->write(0x12, 0x2000, 0xFFFF);
  CHECK(bench.chip->lines() == 262);
  CHECK(bench.chip->height() == 240);
}
