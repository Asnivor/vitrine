// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/k1ge/k1ge.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>

namespace {

using vitrine::devices::K1ge;
using vitrine::devices::K1geKind;

struct Lines {
  void k1ge_line_blank(bool level) {
    counted += level && !blank ? 1 : 0;
    blank = level;
  }
  void k1ge_picture_blank(bool level) { picture_blank = level; }
  void k1ge_line() { ++lines; }
  void k1ge_picture() { ++pictures; }
  bool blank = true;
  bool picture_blank = true;
  int counted = 0;
  int lines = 0;
  int pictures = 0;
};

struct Chip {
  explicit Chip(K1geKind kind) : video(kind) {
    video.power_on();
    write(0x8004, 0xFF);
    write(0x8005, 0xFF);
  }
  void write(std::uint32_t address, std::uint8_t value, bool system = false) { video.write(address, value, system); }
  void colour(unsigned index, std::uint16_t value) {
    write(0x8200 + index * 2, static_cast<std::uint8_t>(value & 0xFF));
    write(0x8201 + index * 2, static_cast<std::uint8_t>(value >> 8));
  }
  // A character full of one of its three colours.
  void full(unsigned character, unsigned dot) {
    for (unsigned at = 0; at < 16; ++at) {
      write(0xA000 + character * 16 + at, static_cast<std::uint8_t>(dot * 0x55));
    }
  }
  void finish() {
    const int before = lines.pictures;
    while (lines.pictures == before) {
      video.step(64, lines);
    }
  }
  [[nodiscard]] unsigned dot(int x, int y) const {
    return video.picture()[static_cast<std::size_t>(y * K1ge::kWidth + x)];
  }
  K1ge video;
  Lines lines;
};

} // namespace

TEST_CASE("K1GE: the pins and the lines", "[k1ge]") {
  Chip chip(K1geKind::K1ge);
  chip.finish();
  CHECK(chip.lines.lines == K1ge::kHeight);
  CHECK_FALSE(chip.lines.picture_blank);
  CHECK((chip.video.read(0x8010) & 0x40) != 0);
  chip.lines = {};
  chip.finish();
  CHECK(chip.lines.lines == K1ge::kLines);
  CHECK(chip.lines.counted == 152); // the lines' starts, from the first
  chip.write(0x8000, 0x00);
  chip.lines = {};
  chip.finish();
  CHECK(chip.lines.counted == 0);
  CHECK(chip.lines.picture_blank);
}

TEST_CASE("K1GE: the planes, the frame and the greys", "[k1ge]") {
  Chip chip(K1geKind::K1ge);
  chip.full(300, 2);
  chip.write(0x9000, 300 & 0xFF); // the first plane's upper left character, with its second palette
  chip.write(0x9001, 0x21);
  chip.write(0x810E, 5);
  chip.write(0x8118, 0x83); // three behind it all
  chip.write(0x8004, 100);
  chip.write(0x8012, 6);
  chip.finish();
  CHECK(chip.dot(0, 0) == 5);
  CHECK(chip.dot(8, 0) == 3);
  CHECK(chip.dot(99, 151) == 3);
  CHECK(chip.dot(100, 0) == 6);
  chip.write(0x8032, 0xFC); // four to the right
  chip.write(0x8012, 0x86);
  chip.finish();
  CHECK(chip.dot(3, 0) == (3U ^ 7U));
  CHECK(chip.dot(4, 0) == (5U ^ 7U));
}

TEST_CASE("K2GE: what is in front of what", "[k1ge]") {
  Chip chip(K1geKind::K2ge);
  chip.full(1, 1);
  chip.colour(0x00 + 3 * 4 + 1, 0x123); // a sprite's fourth colours
  chip.colour(0x40 + 1, 0x456);
  chip.colour(0x80 + 1, 0x789);
  chip.colour(0xF0, 0xABC);
  chip.write(0x8118, 0x80);
  chip.write(0x9000, 1); // the first plane: one character, the second: two
  chip.write(0x9800, 1);
  chip.write(0x9802, 1);
  chip.write(0x8800, 1);
  chip.write(0x8C00, 3);
  chip.write(0x8802, 4); // from the dot 4 to 11
  chip.write(0x8803, 0);
  chip.write(0x8801, 0x10); // between the planes
  chip.finish();            // the first line's sprites have been looked up already
  chip.finish();
  CHECK(chip.dot(0, 0) == 0x456);
  CHECK(chip.dot(4, 0) == 0x456);
  CHECK(chip.dot(8, 0) == 0x123);
  CHECK(chip.dot(12, 0) == 0x789);
  CHECK(chip.dot(16, 0) == 0xABC);
  chip.write(0x8030, 0x80); // the second plane first
  chip.write(0x8801, 0x08);
  chip.finish();
  CHECK(chip.dot(4, 0) == 0x789);
  CHECK(chip.dot(8, 0) == 0x789);
  chip.write(0x8801, 0x18);
  chip.finish();
  CHECK(chip.dot(4, 0) == 0x123);
}

TEST_CASE("K2GE: sprites that hang on one another", "[k1ge]") {
  Chip chip(K1geKind::K1ge);
  chip.full(1, 1);
  chip.write(0x8101, 4);
  chip.write(0x8118, 0x80);
  chip.write(0x8800, 1);
  chip.write(0x8801, 0x18);
  chip.write(0x8802, 20);
  chip.write(0x8803, 30);
  chip.write(0x8804, 1);
  chip.write(0x8805, 0x1E); // eight right and ten down of the first
  chip.write(0x8806, 8);
  chip.write(0x8807, 10);
  chip.finish();
  CHECK(chip.dot(20, 30) == 4);
  CHECK(chip.dot(28, 40) == 4);
  CHECK(chip.dot(35, 47) == 4);
  CHECK(chip.dot(28, 30) == 0);
}

TEST_CASE("K2GE: only the console's own program may choose the old colours", "[k1ge]") {
  Chip chip(K1geKind::K2ge);
  chip.write(0x87E2, 0x80);
  CHECK(chip.video.read(0x87E2) == 0);
  chip.write(0x87E2, 0x80, true);
  CHECK(chip.video.read(0x87E2) == 0x80);
  chip.full(1, 1);
  chip.write(0x9000, 1);
  chip.write(0x9001, 0x20);
  chip.write(0x810D, 6);
  chip.colour(0xD0 + 8 + 6, 0x321);
  chip.finish();
  CHECK(chip.dot(0, 0) == 0x321);
}

TEST_CASE("K1GE: a change in the middle of a line", "[k1ge]") {
  Chip chip(K1geKind::K1ge);
  chip.write(0x8118, 0x81);
  chip.finish();
  while (chip.video.line() != 0) {
    chip.video.step(5, chip.lines);
  }
  chip.video.step(240, chip.lines);
  const int now = chip.video.read(0x8008) * 4 / 3;
  chip.write(0x8118, 0x82);
  chip.finish();
  CHECK(chip.dot(now - 3, 0) == 1);
  CHECK(chip.dot(now + 3, 0) == 2);
}
