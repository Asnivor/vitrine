// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/toby/toby.h"

#include <catch2/catch_test_macros.hpp>

#include <array>

namespace vitrine::devices {
namespace {
constexpr NubusBeam kShowing{10, 0};
constexpr NubusBeam kBlank{500, 0};
constexpr std::uint32_t kDepth = 0x8003c;
constexpr std::uint32_t kPaletteIndex = 0x90004;
constexpr std::uint32_t kPaletteData = 0x90008;
} // namespace

TEST_CASE("The Macintosh II Video Card shows its memory through its palette", "[toby][mac]") {
  TobyCard card({});
  card.write(kDepth, 0xcf, 1); // inverted: depth 3, eight bits a pixel
  REQUIRE(card.bits_per_pixel() == 8);
  card.write(kPaletteIndex, 0xff - 0x12, 1);
  for (const int part : {0x11, 0x22, 0x33}) {
    card.write(kPaletteData, static_cast<std::uint32_t>(0xff - part), 1);
  }
  // the second pixel of the second row
  card.write(0x20 + 1024 + 1, 0xff - 0x12, 1);
  std::array<std::uint32_t, 640> row{};
  card.draw(1, row);
  CHECK(row[1] == 0xff112233);
  CHECK(row[0] == 0xff000000);
  CHECK(card.read(0x20 + 1024 + 1, 1, kShowing) == 0xff - 0x12);
  CHECK(card.read(0x700000 + 0x20 + 1024, 2, kShowing) == 0x00ed); // it repeats each megabyte
}

TEST_CASE("The Macintosh II Video Card interrupts at the end of the picture", "[toby][mac]") {
  TobyCard card({});
  card.start_blanking();
  CHECK_FALSE(card.interrupt());
  card.write(0xa0000, 0, 1);
  card.start_blanking();
  CHECK(card.interrupt());
  card.write(0xa0000, 0, 1);
  CHECK_FALSE(card.interrupt());
  card.write(0xa0004, 0, 1);
  card.start_blanking();
  CHECK_FALSE(card.interrupt());
  CHECK(card.read(0xd0003, 1, kShowing) == 0xff);
  CHECK(card.read(0xd0003, 1, kBlank) == 0);
}

} // namespace vitrine::devices
