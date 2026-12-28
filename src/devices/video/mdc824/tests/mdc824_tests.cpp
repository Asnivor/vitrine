// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/mdc824/mdc824.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <vector>

namespace vitrine::devices {
namespace {
constexpr NubusBeam kShowing{10, 0};
constexpr std::uint32_t kControl = 0x200000;
constexpr std::uint32_t kPreload = 0x200004;
constexpr std::uint32_t kBase = 0x200008;
constexpr std::uint32_t kStride = 0x20000c;
constexpr std::uint32_t kInterruptControl = 0x20013c;
constexpr std::uint32_t kInterruptClear = 0x200148;
constexpr std::uint32_t kBeam = 0x2001c0;
constexpr std::uint32_t kVerticalBackPorch = 0x200128;
constexpr std::uint32_t kVerticalSync = 0x20012c;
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

TEST_CASE("The 8*24 card starts with its controller registers cleared", "[mdc824][mac]") {
  Mdc824Card card({}, Mdc824Card::Monitor::kRgb13, Mdc824Card::kHalfMemory);

  // The reset control value leaves transfer, convolution and packed RGB off.
  CHECK(card.read(kControl, 4, kShowing) == 0x0c02);
  CHECK(card.read(kPreload, 4, kShowing) == 256 - 8);
  CHECK(card.read(kBase, 4, kShowing) == 0);
  CHECK(card.read(kStride, 4, kShowing) == 80 / 4);
  CHECK(card.bits_per_pixel() == 1);

  card.write(16, 0x12345678, 4);
  CHECK(card.read(16, 4, kShowing) == 0x12345678);
  card.reset();
  CHECK(card.read(16, 4, kShowing) == 0);
  CHECK(card.read(kPreload, 4, kShowing) == 256 - 8);
}

TEST_CASE("The 8*24 card masks and reads back controller registers", "[mdc824][mac]") {
  Mdc824Card card({}, Mdc824Card::Monitor::kRgb12, Mdc824Card::kFullMemory);

  card.write(kControl, 0x8002, 4); // 0x8000 is reset and is not stored
  card.write(kPreload, 0x01ff, 4);
  card.write(kBase, 0x1234, 4);
  card.write(kStride, 0xabcd, 4);
  card.write(kVerticalBackPorch, 0x1040, 4);
  card.write(kVerticalSync, 0x20ff, 4);

  CHECK(card.read(kControl, 4, kShowing) == 0x0402);
  CHECK(card.read(kPreload, 4, kShowing) == 0xff);
  CHECK(card.read(kBase, 4, kShowing) == 0x1234);
  CHECK(card.read(kStride, 4, kShowing) == 0xabcd);
  CHECK(card.read(kVerticalBackPorch, 4, kShowing) == 0x040);
  CHECK(card.read(kVerticalSync, 4, kShowing) == 0x0ff);
}

TEST_CASE("The 8*24 card reports beam periods and line blanking", "[mdc824][mac]") {
  Mdc824Card card({}, Mdc824Card::Monitor::kRgb13, Mdc824Card::kFullMemory);
  card.write(kVerticalBackPorch, 64, 4); // 64 half-lines means 32 full lines
  card.write(kVerticalSync, 32, 4);      // 32 half-lines means 16 full lines

  NubusBeam active{479, 639};
  NubusBeam sync{480, 639};
  NubusBeam back_porch{500, 639};
  NubusBeam blank{479, 640};
  CHECK(card.read(kBeam, 4, active) == 0xe);     // active, no line blanking
  CHECK(card.read(kBeam, 4, sync) == 0xb);       // vertical sync
  CHECK(card.read(kBeam, 4, back_porch) == 0xd); // vertical back porch
  CHECK(card.read(kBeam, 4, blank) == 0x2e);     // active with line blanking
}

TEST_CASE("The 8*24 card restores a palette write in the middle", "[mdc824][mac]") {
  Mdc824Card first({}, Mdc824Card::Monitor::kRgb13, Mdc824Card::kHalfMemory);
  Mdc824Card second({}, Mdc824Card::Monitor::kRgb13, Mdc824Card::kHalfMemory);

  first.write(kControl, 0x40, 4); // transfer on
  first.write(kStride, 640 / 4, 4);
  first.write(kDepth, 0x18, 4); // eight bits a pixel
  first.write(kPaletteIndex, 5, 1);
  first.write(kPaletteData, 0x10, 1);
  first.write(kPaletteData, 0x20, 1);

  std::vector<std::byte> state;
  {
    auto archive = vitrine::emu::StateArchive::writer(state);
    first.sync_state(archive);
  }
  {
    auto archive = vitrine::emu::StateArchive::reader(state);
    second.sync_state(archive);
  }

  first.write(kPaletteData, 0x30, 1);
  second.write(kPaletteData, 0x30, 1);

  first.write(643, 5, 1);
  second.write(643, 5, 1);
  std::array<std::uint32_t, 640> first_row{};
  std::array<std::uint32_t, 640> second_row{};
  first.draw(1, first_row);
  second.draw(1, second_row);
  CHECK(first_row[3] == 0xff102030);
  CHECK(second_row[3] == 0xff102030);
}

} // namespace vitrine::devices
