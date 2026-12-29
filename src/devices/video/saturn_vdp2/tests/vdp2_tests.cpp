// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/saturn_vdp1/vdp1.h"
#include "devices/video/saturn_vdp2/vdp2.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>

using vitrine::devices::SaturnVdp1;
using vitrine::devices::SaturnVdp2;

namespace {

struct Bench final : SaturnVdp2::Console {
  int lines = 0, pictures = 0, lines_of_picture = 0;
  std::int64_t began = 0, took = 0;
  std::unique_ptr<SaturnVdp1> sprites = std::make_unique<SaturnVdp1>();
  std::unique_ptr<SaturnVdp2> chip;

  explicit Bench(bool pal) {
    sprites->power_on();
    chip = std::make_unique<SaturnVdp2>(*this, *sprites, pal);
    chip->power_on(0);
    chip->write(0, 0x8000, 0xFFFF);
  }
  void hblank(bool /*in_vblank*/, std::int64_t /*now*/) override { ++lines; }
  void vblank(bool begins, std::int64_t now) override {
    if (begins) {
      lines_of_picture = lines;
      lines = 0;
      took = now - began;
      began = now;
      ++pictures;
    }
  }
  void before_vblank(std::int64_t /*now*/) override {}
  void run_pictures(int count) {
    const int until = pictures + count;
    while (pictures < until) {
      chip->run_to(chip->next_event());
    }
  }
  [[nodiscard]] std::uint32_t dot(std::size_t x, std::size_t y) const {
    return chip->pixels()[y * static_cast<std::size_t>(chip->dots()) + x] & 0xFFFFFF;
  }
};

} // namespace

TEST_CASE("Saturn's VDP2: its pictures have the lines of the television", "[saturn_vdp2]") {
  Bench american(false);
  american.run_pictures(3);
  CHECK(american.lines_of_picture == 263);
  CHECK(american.took == 263 * 1708);
  CHECK(american.chip->dots() == 320);
  CHECK(american.chip->lines() == 224);
  Bench european(true);
  european.run_pictures(3);
  CHECK(european.lines_of_picture == 313);
}

TEST_CASE("Saturn's VDP2: the back screen and a bitmap over it", "[saturn_vdp2]") {
  Bench bench(false);
  SaturnVdp2& chip = *bench.chip;
  chip.write_memory(0x7FFFE, 0x7C00, 0xFFFF); // blue
  chip.write(0xAC, 3, 0xFFFF);
  chip.write(0xAE, 0xFFFF, 0xFFFF);
  bench.run_pictures(2);
  const std::uint32_t blue = bench.dot(5, 5);
  CHECK((blue & 0xFFFF00) == 0);
  CHECK((blue & 0xFF) >= 0xF8);

  // The first plane as a bitmap of 512 by 256 dots of 256 colours, with dot (5,5) in colour 1.
  chip.write_memory(5 * 512 + 4, 1, 0x00FF);
  chip.write_colour(2, 0x001F, 0xFFFF); // red
  chip.write(0x10, 0x44FF, 0xFFFF);     // two accesses to dots
  chip.write(0x12, 0xFFFF, 0xFFFF);
  chip.write(0x28, 0x12, 0xFFFF);
  chip.write(0x78, 1, 0xFFFF); // a step of one dot each way
  chip.write(0x7C, 1, 0xFFFF);
  chip.write(0xF8, 1, 0xFFFF);
  chip.write(0x20, 1, 0xFFFF);
  bench.run_pictures(2);
  CHECK((bench.dot(5, 5) & 0xFFFF) == 0);
  CHECK(bench.dot(5, 5) >> 16 >= 0xF8);
  CHECK(bench.dot(6, 5) == blue);
  CHECK(bench.dot(5, 6) == blue);
}
