// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/mdc824/mdc824.h"

#include <catch2/catch_test_macros.hpp>

#include <array>

namespace vitrine::devices {
namespace {
constexpr NubusBeam kShowing{10, 0};
constexpr std::uint32_t kControl = 0x200000;
constexpr std::uint32_t kStride = 0x20000c;
constexpr std::uint32_t kInterruptControl = 0x20013c;
constexpr std::uint32_t kInterruptClear = 0x200148;
constexpr std::uint32_t kPaletteIndex = 0x200200;
constexpr std::uint32_t kPaletteData = 0x200204;
constexpr std::uint32_t kDepth = 0x200208;
} // namespace

TEST_CASE("The 8*24 card tells its monitor by the sense lines", "[mdc824][mac]") {
  Mdc824Card card({}, Mdc824Card::Monitor::kRgb16, Mdc824Card::kFullMemory);
  const auto sense = [&](std::uint32_t pulled) {
    card.write(kControl, pulled << 9, 4);
    return (card.read(kControl, 4, kShowing) >> 9) & 7;
  };
  CHECK(sense(0) == 7);
  CHECK(sense(4) == 2);
  CHECK(sense(2) == 5);
  CHECK(sense(1) == 2);
}

TEST_CASE("The 8*24 card shows indexed and 24-bit pixels", "[mdc824][mac]") {
  Mdc824Card card({}, Mdc824Card::Monitor::kRgb13, Mdc824Card::kFullMemory);
  std::array<std::uint32_t, 640> row{};
  card.write(kControl, 0x40, 2); // a word, repeated on both halves of the bus
  card.write(kStride, 640 / 4, 4);
  card.write(kDepth, 0x18, 4); // eight bits
  REQUIRE(card.bits_per_pixel() == 8);
  card.write(kPaletteIndex, 5, 1);
  for (const std::uint32_t part : {0x10u, 0x20u, 0x30u}) {
    card.write(kPaletteData, part, 1);
  }
  card.write(640 + 3, 5, 1);
  card.draw(1, row);
  CHECK(row[3] == 0xff102030);
  CHECK(row[2] == 0xff000000);

  card.write(kControl, 0x44, 4); // packed
  card.write(kStride, 640 * 3 / 8, 4);
  card.write(kDepth, 0x1a, 4);
  REQUIRE(card.bits_per_pixel() == 24);
  card.write((640 + 7) * 4, 0x00abcdef, 4);
  card.draw(1, row);
  CHECK(row[7] == 0xffabcdef);
  CHECK(card.read((640 + 7) * 4, 4, kShowing) == 0x00abcdef);
}

TEST_CASE("The 8*24 card interrupts when it is let", "[mdc824][mac]") {
  Mdc824Card card({}, Mdc824Card::Monitor::kRgb12, Mdc824Card::kHalfMemory);
  card.start_blanking();
  CHECK_FALSE(card.interrupt());
  card.write(kInterruptControl, 0, 4);
  card.start_blanking();
  CHECK(card.interrupt());
  card.write(kInterruptClear, 0, 4);
  CHECK_FALSE(card.interrupt());
}

} // namespace vitrine::devices
