// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/toby/toby.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <vector>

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

TEST_CASE("The Macintosh II Video Card reset restores one-bit depth and disables blanking", "[toby][mac]") {
  vitrine::devices::TobyCard card({});
  card.write(0x8003c, 0xcf, 1); // 0xcf stores depth 3, eight bits a pixel
  REQUIRE(card.bits_per_pixel() == 8);
  card.write(0xa0000, 0, 1);
  card.start_blanking();
  REQUIRE(card.interrupt());

  card.reset();

  CHECK(card.bits_per_pixel() == 1);
  CHECK_FALSE(card.interrupt());
  card.start_blanking();
  CHECK_FALSE(card.interrupt());
}

TEST_CASE("The Macintosh II Video Card selects all four pixel depths", "[toby][mac]") {
  vitrine::devices::TobyCard card({});
  for (const int depth : {0, 1, 2, 3}) {
    // The written byte is inverted; 0xff minus 0x10 times the depth puts depth in TFB register 15's high nibble.
    const std::uint8_t written = static_cast<std::uint8_t>(0xff - static_cast<std::uint8_t>(depth << 4));
    card.write(0x8003c, written, 1);
    CHECK(card.bits_per_pixel() == (1 << depth));
  }
}

TEST_CASE("The Macintosh II Video Card sequences palette colours and advances the index", "[toby][mac]") {
  vitrine::devices::TobyCard card({});
  card.write(0x90004, static_cast<std::uint32_t>(0xff - 0x12), 1);
  CHECK(card.read(0x90004, 1, vitrine::devices::NubusBeam{10, 0}) == static_cast<std::uint32_t>(0xff - 0x12));

  card.write(0x90008, static_cast<std::uint32_t>(0xff - 0x11), 1);
  card.write(0x90008, static_cast<std::uint32_t>(0xff - 0x22), 1);
  card.write(0x90008, static_cast<std::uint32_t>(0xff - 0x33), 1);
  card.write(0x90004, static_cast<std::uint32_t>(0xff - 0x12), 1);

  CHECK(card.read(0x90008, 1, vitrine::devices::NubusBeam{10, 0}) == static_cast<std::uint32_t>(0xff - 0x11));
  CHECK(card.read(0x90008, 1, vitrine::devices::NubusBeam{10, 0}) == static_cast<std::uint32_t>(0xff - 0x22));
  CHECK(card.read(0x90008, 1, vitrine::devices::NubusBeam{10, 0}) == static_cast<std::uint32_t>(0xff - 0x33));
}

TEST_CASE("The Macintosh II Video Card repeats its memory each megabyte", "[toby][mac]") {
  vitrine::devices::TobyCard card({});
  card.write(0x20 + 1, static_cast<std::uint32_t>(0xff - 0x12), 1);

  CHECK(card.peek(0x20 + 1) == static_cast<std::uint8_t>(0xff - 0x12));
  CHECK(card.read(0x100000 + 0x20 + 1, 1, vitrine::devices::NubusBeam{10, 0}) ==
        static_cast<std::uint32_t>(0xff - 0x12));
}

TEST_CASE("The Macintosh II Video Card palette and pixel state restores together", "[toby][mac]") {
  vitrine::devices::TobyCard first({});
  first.write(0x8003c, 0xcf, 1);
  first.write(0x90004, static_cast<std::uint32_t>(0xff - 0x12), 1);
  first.write(0x90008, static_cast<std::uint32_t>(0xff - 0x11), 1);
  first.write(0x90008, static_cast<std::uint32_t>(0xff - 0x22), 1);
  first.write(0x90008, static_cast<std::uint32_t>(0xff - 0x33), 1);
  first.write(0x20 + 1, static_cast<std::uint32_t>(0xff - 0x12), 1);
  first.write(0xa0000, 0, 1);
  first.start_blanking();

  std::vector<std::byte> state;
  {
    auto writer = vitrine::emu::StateArchive::writer(state);
    first.sync_state(writer);
    writer.finish();
  }

  vitrine::devices::TobyCard second({});
  {
    auto reader = vitrine::emu::StateArchive::reader(state);
    second.sync_state(reader);
    reader.finish();
  }

  std::array<std::uint32_t, 640> first_row{};
  std::array<std::uint32_t, 640> second_row{};
  first.draw(0, first_row);
  second.draw(0, second_row);
  CHECK(second.bits_per_pixel() == first.bits_per_pixel());
  CHECK(second.interrupt() == first.interrupt());
  CHECK(second_row == first_row);
  CHECK(second.peek(0x20 + 1) == first.peek(0x20 + 1));
}
