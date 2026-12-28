// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/snk_lspc/snk_lspc.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using vitrine::devices::SnkLspc;

namespace {

constexpr std::uint16_t kWhite = 0x7FFF;
constexpr std::uint16_t kBlack = 0x8000;

struct Bench {
  // A tile whose dots are all 1, and another whose left column alone is.
  Bench() : tiles(3 * 128) {
    for (std::size_t line = 0; line < 32; ++line) {
      tiles[128 + line * 4] = 0xFF;
      if (line >= 16) {
        tiles[256 + line * 4] = 0x01;
      }
    }
    chip.set_graphics(tiles, {}, SnkLspc::FixBanks::None);
    chip.write(6, 7);
    chip.write(2, 1);
    chip.write_color(0xFFF, kBlack);
    chip.write_color(0x11, kWhite);
  }

  void put(std::uint16_t address, std::uint16_t value) {
    chip.write(0, address);
    chip.write(1, value);
  }
  // One of the sprites at a place in the picture, with the first set of colours.
  void sprite(unsigned number, unsigned tile, unsigned x, unsigned y, unsigned tiles_down, unsigned shrink) {
    for (unsigned row = 0; row < 32; ++row) {
      put(static_cast<std::uint16_t>(number * 64 + row * 2), static_cast<std::uint16_t>(tile));
      put(static_cast<std::uint16_t>(number * 64 + row * 2 + 1), 0x0100);
    }
    put(static_cast<std::uint16_t>(0x8000 + number), static_cast<std::uint16_t>(shrink));
    put(static_cast<std::uint16_t>(0x8200 + number), static_cast<std::uint16_t>((496 - y) << 7 | tiles_down));
    put(static_cast<std::uint16_t>(0x8400 + number), static_cast<std::uint16_t>(x << 7));
  }
  void frame() { chip.run(SnkLspc::kFrameCycles); }
  [[nodiscard]] bool lit(int x, int y) const {
    return (chip.pixels()[static_cast<std::size_t>(y * SnkLspc::kWidth + x)] & 0xFFFFFF) == 0xFFFFFF;
  }
  [[nodiscard]] int lit_in_row(int y) const {
    int count = 0;
    for (int x = 0; x < SnkLspc::kWidth; ++x) {
      count += lit(x, y) ? 1 : 0;
    }
    return count;
  }

  std::vector<std::uint8_t> tiles;
  SnkLspc chip;
};

} // namespace

TEST_CASE("LSPC: the interrupts of power-on, the timer and the blank", "[snk_lspc]") {
  SnkLspc chip;
  CHECK(chip.interrupt_level() == 3);
  chip.write(6, 1);
  CHECK(chip.interrupt_level() == 0);
  chip.run(240 * SnkLspc::kLineCycles + 28);
  CHECK(chip.interrupt_level() == 0);
  chip.run(1);
  CHECK(chip.interrupt_level() == 1);
  chip.write(6, 4);
  CHECK(chip.interrupt_level() == 0);
  chip.write(3, 0x30); // interrupts, and it begins when the lower half is written
  chip.write(4, 0);
  chip.write(5, 9);
  chip.run(19);
  CHECK(chip.interrupt_level() == 0);
  chip.run(1);
  CHECK(chip.interrupt_level() == 2);
}

TEST_CASE("LSPC: the counter runs from F8h to 1FFh", "[snk_lspc]") {
  SnkLspc chip;
  CHECK(chip.read(3) >> 7 == 0x100);
  chip.run(SnkLspc::kLineCycles);
  CHECK(chip.read(3) >> 7 == 0x101);
  chip.run(255 * SnkLspc::kLineCycles);
  CHECK(chip.read(3) >> 7 == 0x0F8);
  chip.run(8 * SnkLspc::kLineCycles);
  CHECK(chip.read(3) >> 7 == 0x100);
}

TEST_CASE("LSPC: a step stays in its half of the memory", "[snk_lspc]") {
  Bench bench;
  bench.chip.write(2, 2);
  bench.chip.write(0, 0x7FFF);
  bench.chip.write(1, 0x1234);
  bench.chip.write(1, 0x5678);
  CHECK(bench.chip.memory()[0x7FFF] == 0x1234);
  CHECK(bench.chip.memory()[0x0001] == 0x5678);
}

TEST_CASE("LSPC: sprites have their place, size and turn", "[snk_lspc]") {
  Bench bench;
  SECTION("whole") {
    bench.sprite(1, 1, 100, 50, 1, 0x0FFF);
    bench.frame();
    bench.frame();
    CHECK_FALSE(bench.lit(99, 50));
    CHECK(bench.lit(100, 50));
    CHECK(bench.lit(115, 65));
    CHECK_FALSE(bench.lit(116, 50));
    CHECK_FALSE(bench.lit(100, 49));
    CHECK_FALSE(bench.lit(100, 66));
  }
  SECTION("shrunk") {
    bench.sprite(1, 1, 100, 50, 1, 0x077F);
    bench.frame();
    bench.frame();
    CHECK(bench.lit_in_row(50) == 8);
    CHECK(bench.lit_in_row(57) == 8);
    CHECK(bench.lit_in_row(58) == 8); // the place it has stays as high: the map's next tile
    CHECK(bench.lit_in_row(65) == 8);
    CHECK(bench.lit_in_row(66) == 0);
  }
  SECTION("joined to the one before") {
    bench.sprite(1, 1, 100, 50, 2, 0x07FF);
    bench.sprite(2, 1, 0, 0, 0, 0x0FFF);
    bench.put(0x8202, 0x40);
    bench.frame();
    bench.frame();
    CHECK(bench.lit_in_row(50) == 24);
    CHECK(bench.lit_in_row(81) == 24);
    CHECK(bench.lit_in_row(82) == 0);
  }
  SECTION("turned across") {
    bench.sprite(1, 2, 100, 50, 1, 0x0FFF);
    bench.sprite(2, 2, 200, 50, 1, 0x0FFF);
    bench.put(2 * 64 + 1, 0x0101);
    bench.frame();
    bench.frame();
    CHECK(bench.lit(100, 50));
    CHECK(bench.lit(215, 50));
    CHECK(bench.lit_in_row(50) == 2);
  }
  SECTION("96 on a line") {
    for (unsigned number = 1; number <= 100; ++number) {
      bench.sprite(number, 2, number * 3, 50, 1, 0x0FFF);
    }
    bench.frame();
    bench.frame();
    CHECK(bench.lit_in_row(50) == 96);
    CHECK(bench.lit(288, 50));
    CHECK_FALSE(bench.lit(291, 50));
  }
}

TEST_CASE("LSPC: a colour that is written in a line changes there", "[snk_lspc]") {
  Bench bench;
  bench.frame();
  bench.chip.run(16 * SnkLspc::kLineCycles + 56 + 2 * 100);
  bench.chip.write_color(0xFFF, kWhite);
  bench.chip.run(SnkLspc::kLineCycles);
  CHECK_FALSE(bench.lit(99, 0));
  CHECK(bench.lit(100, 0));
}
