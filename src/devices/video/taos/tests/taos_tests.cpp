// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/taos/taos.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using vitrine::devices::Taos;

TEST_CASE("Taos: 256 colours and 32,768, its timing, and the interrupt at the picture's end", "[taos]") {
  constexpr std::size_t kBase = 0, kRowBytes = 1, kColourMode = 2, kControl = 8, kPins = 0x1A, kEnables = 0x1F,
                        kClear = 0x20;
  constexpr std::uint32_t kPictureOn = 0x0100'0000, kBlank = 0x2000'0000;
  Taos chip;
  chip.set_output(Taos::Output::kPal);
  CHECK(chip.read(kPins) >> 29 == 3);
  // 4 x 2 pixels of 8 x 4
  constexpr struct {
    std::size_t index;
    std::uint32_t value;
  } kTiming[] = {{0x0D, 2}, {0x0F, 6}, {0x10, 8}, {0x15, 1}, {0x16, 3}, {0x19, 4}};
  for (const auto& entry : kTiming) {
    chip.write(entry.index, entry.value << 20);
  }
  REQUIRE(chip.timing().width == 4);
  REQUIRE(chip.timing().height == 2);
  CHECK(chip.timing().field_pixels() == 32);

  chip.write(kBase, 16 << 12);
  chip.write(kRowBytes, 32 << 20);
  chip.write_colour(5, 0x112233'00);
  chip.write_colour(31, 0xFF8040'00);
  chip.memory()[16] = 5;
  chip.memory()[16 + 32 + 3] = 31;
  std::vector<std::uint32_t> pixels(8);
  chip.draw(pixels, 4);
  CHECK(pixels[0] == 0xFF000000); // off
  chip.write(kControl, kPictureOn);
  chip.draw(pixels, 4);
  CHECK(pixels[0] == 0xFF112233);
  CHECK(pixels[7] == 0xFFFF8040);

  chip.write(kColourMode, 0x8000'0000);
  chip.memory()[16] = 0x7C; // red 31, green 0, blue 5
  chip.memory()[17] = 0x05;
  chip.draw(pixels, 4);
  CHECK(pixels[0] == 0xFFFF0033);

  chip.write(kEnables, kBlank);
  chip.set_blank(true);
  CHECK(chip.interrupt());
  chip.write(kClear, kBlank);
  CHECK_FALSE(chip.interrupt());
}
