// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/huc6261/huc6261.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using vitrine::devices::HuC6261;

namespace {

constexpr std::uint32_t kKingFirst = 1U << 28;

struct Bench {
  HuC6261 encoder;
  std::vector<std::uint16_t> back = std::vector<std::uint16_t>(1024), front = std::vector<std::uint16_t>(1024);
  HuC6261::PictureLine king{}, rainbow{};
  std::vector<std::uint32_t> out = std::vector<std::uint32_t>(HuC6261::kClocks);

  Bench() { encoder.reset(); }
  void set(int index, int value) {
    encoder.write(0, static_cast<std::uint16_t>(index));
    encoder.write(1, static_cast<std::uint16_t>(value));
  }
  void colour(int index, int value) {
    set(1, index);
    set(2, value);
  }
  // The colour in the middle of a line of the picture.
  std::uint32_t middle(int line = 100) {
    encoder.begin_line(0);
    encoder.begin_line(line);
    encoder.draw(HuC6261::kLineClocks, {back, front, king, rainbow}, out);
    return out[encoder.fast() ? 528 : 132];
  }
};

} // namespace

TEST_CASE("HuC6261: colours are written one after another, and reading goes on as well", "[huc6261][pcfx]") {
  Bench bench;
  bench.set(1, 0x1FF);
  bench.encoder.write(0, 2);
  bench.encoder.write(1, 0x1234);
  bench.encoder.write(1, 0x5678); // round to the first
  CHECK(bench.encoder.palette()[0x1FF] == 0x1234);
  CHECK(bench.encoder.palette()[0] == 0x5678);
  bench.set(1, 0x1FF);
  bench.encoder.write(0, 3);
  CHECK(bench.encoder.read(1) == 0x1234);
  CHECK(bench.encoder.read(1) == 0x5678);
}

TEST_CASE("HuC6261: Y, U and V", "[huc6261][pcfx]") {
  Bench bench;
  bench.set(0, 0x100); // a layer that has nothing, so that the first colour shows
  bench.colour(0, 0x8088);
  CHECK(bench.middle() == 0xFF808080);
  bench.colour(0, 0x808F); // V alone is red, and takes some green
  const std::uint32_t red = bench.middle();
  CHECK((red >> 16 & 0xFF) > 0xF0);
  CHECK((red >> 8 & 0xFF) < 0x40);
  CHECK((red & 0xFF) == 0x80);
}

TEST_CASE("HuC6261: the layers by their priorities, and by themselves with the same", "[huc6261][pcfx]") {
  Bench bench;
  bench.colour(1, 0x1088);     // tiles
  bench.colour(0x101, 0x2088); // the first of the HuC6272's
  bench.set(5, 0x0080);
  bench.back.assign(1024, 1);
  bench.king.fill(kKingFirst | 1);
  bench.set(0, 0x0500);
  bench.set(8, 0x0002);
  bench.set(9, 0x0001);
  CHECK(bench.middle() == 0xFF101010);
  bench.set(9, 0x0003);
  CHECK(bench.middle() == 0xFF202020);
  bench.set(9, 0x0002);
  CHECK(bench.middle() == 0xFF101010);
  bench.set(0, 0x0400); // the tiles off
  CHECK(bench.middle() == 0xFF202020);
}

TEST_CASE("HuC6261: half of one layer and half of what is behind it", "[huc6261][pcfx]") {
  Bench bench;
  bench.colour(1, 0x4088);
  bench.colour(0x101, 0x8088);
  bench.set(5, 0x0080);
  bench.back.assign(1024, 1);
  bench.king.fill(kKingFirst | 1);
  bench.set(0, 0x0500);
  bench.set(8, 0x0001);
  bench.set(9, 0x0002);
  bench.set(14, 0x0010); // the first layer of the HuC6272 through the first pair
  bench.set(16, 0x444);
  bench.set(17, 0x444);
  CHECK(bench.middle() == 0xFF606060);
  bench.back.assign(1024, 0); // with nothing behind it there is nothing to mix
  CHECK(bench.middle() == 0xFF808080);
}

TEST_CASE("HuC6261: two chips' dots together for 256 colours", "[huc6261][pcfx]") {
  Bench bench;
  bench.colour(0x12, 0x3088);
  bench.colour(2, 0x5088);
  bench.back.assign(1024, 0x001);
  bench.front.assign(1024, 0x082);
  bench.set(0, 0x0100);
  bench.colour(0x82, 0x5088);
  CHECK(bench.middle() == 0xFF505050); // the front one covers the other
  bench.set(0, 0x0140);
  CHECK(bench.middle() == 0xFF303030);
}

TEST_CASE("HuC6261: the lines, the fields and where the beam is", "[huc6261][pcfx]") {
  Bench bench;
  CHECK(bench.encoder.lines() == 263);
  bench.set(0, 0x0001);
  bench.encoder.begin_line(0);
  CHECK(bench.encoder.lines() == 262);
  bench.encoder.begin_line(100);
  bench.encoder.set_clock(10);
  CHECK(bench.encoder.read(0) == (0x8000 | 100 << 5));
  bench.encoder.set_clock(HuC6261::kSyncStart);
  CHECK(bench.encoder.read(0) == 100 << 5);
  bench.set(0, 0x0002); // two fields in turn, from the next picture on
  CHECK_FALSE(bench.encoder.interlaced());
  bench.encoder.begin_line(0);
  CHECK(bench.encoder.interlaced());
  CHECK(bench.encoder.odd_field());
  bench.encoder.begin_line(0);
  CHECK_FALSE(bench.encoder.odd_field());
}

TEST_CASE("HuC6261: a colour that takes the packed picture away", "[huc6261][pcfx]") {
  Bench bench;
  HuC6261::PictureLine line{};
  line[0] = 0;
  line[1] = 0x204060;
  line[2] = 0x304060;
  auto first = line;
  bench.encoder.key(first); // with no key, only what is nothing
  CHECK(first[0] == 0);
  CHECK(first[1] == (0x204060U | HuC6261::kDirect));
  bench.set(10, 0x2F10); // Y from 10h to 2Fh, any U and V
  bench.set(11, 0xFF00);
  bench.set(12, 0xFF00);
  bench.encoder.key(line);
  CHECK(line[1] == 0);
  CHECK(line[2] == (0x304060U | HuC6261::kDirect));
}
