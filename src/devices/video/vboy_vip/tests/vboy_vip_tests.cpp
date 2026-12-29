// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/vboy_vip/vboy_vip.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <vector>

namespace {

using vitrine::devices::VboyVip;

constexpr std::uint32_t kMaps = 0x20000;
constexpr std::uint32_t kWorlds = 0x3D800;
constexpr std::uint32_t kColumns = 0x3DC00;
constexpr std::uint32_t kObjects = 0x3E000;
constexpr std::uint32_t kCharacters = 0x78000;
constexpr std::uint32_t kPending = 0x5F800, kEnabled = 0x5F802, kClear = 0x5F804;
constexpr std::uint32_t kDisplayStatus = 0x5F820, kDisplay = 0x5F822, kBrightness = 0x5F824;
constexpr std::uint32_t kDrawingStatus = 0x5F840, kDrawing = 0x5F842, kObjectEnds = 0x5F848;
constexpr std::uint32_t kPalettes = 0x5F860, kBackground = 0x5F870;

// The character 1 is full of the colour 3; light 8, 8 and 24.
struct Picture {
  Picture() : chip(std::make_unique<VboyVip>()) {
    chip->power_on();
    for (std::uint32_t line = 0; line < 8; ++line) {
      chip->write(kCharacters + 16 + line * 2, 0xFFFF);
    }
    for (std::uint32_t entry = 0; entry < 512; ++entry) {
      chip->write(kColumns + entry * 2, 0xFF);
    }
    for (std::uint32_t palette = 0; palette < 8; ++palette) {
      chip->write(kPalettes + palette * 2, 0xE4);
    }
    for (std::uint32_t which = 0; which < 3; ++which) {
      chip->write(kBrightness + which * 2, 8);
    }
    world(30, {0x0040});
    chip->write(kDisplay, 0x0302);
    chip->write(kDrawing, 0x0002);
  }
  void world(std::uint32_t index, std::initializer_list<int> halves) {
    std::uint32_t address = kWorlds + index * 32;
    for (const int half : halves) {
      chip->write(address, static_cast<std::uint16_t>(half & 0xFFFF));
      address += 2;
    }
  }
  void frames(int count) { chip->advance(count * VboyVip::kFrameClocks); }
  [[nodiscard]] int dot(std::size_t eye, int x, int y) const {
    return chip->picture(eye)[static_cast<std::size_t>(y * VboyVip::kWidth + x)];
  }
  std::unique_ptr<VboyVip> chip;
};

} // namespace

TEST_CASE("Virtual Boy picture: a world, nearer to one than to the other", "[vboy_vip]") {
  Picture picture;
  picture.chip->write(kMaps + 2 * 64 * 2, 1); // the third line, the first column
  // Both eyes; at 100, two to each side; line 50; the map's line 16 on top; 8 by 8
  picture.world(31, {0xC000, 100, 2, 50, 0, 0, 16, 7, 7});
  picture.frames(3);
  CHECK(picture.dot(0, 98, 50) == 24);
  CHECK(picture.dot(0, 105, 57) == 24);
  CHECK(picture.dot(0, 97, 50) == 0);
  CHECK(picture.dot(0, 106, 50) == 0);
  CHECK(picture.dot(0, 98, 58) == 0);
  CHECK(picture.dot(1, 102, 50) == 24);
  CHECK(picture.dot(1, 101, 50) == 0);
}

TEST_CASE("Virtual Boy picture: worlds shifted line by line, and leaning ones", "[vboy_vip]") {
  Picture picture;
  picture.chip->write(kMaps, 1);
  constexpr std::uint32_t kEntries = 0x30000;
  picture.chip->write(kEntries + 4 * 3, 0xFFFC);     // the fourth line, the left eye: four to the right
  picture.chip->write(kEntries + 4 * 3 + 2, 0xFFFE); // the right one: two
  picture.world(31, {0xD000, 0, 0, 0, 0, 0, 0, 19, 7, 0x8000});
  picture.frames(3);
  CHECK(picture.dot(0, 7, 2) == 24);
  CHECK(picture.dot(0, 8, 2) == 0);
  CHECK(picture.dot(0, 3, 3) == 0);
  CHECK(picture.dot(0, 11, 3) == 24);
  CHECK(picture.dot(1, 11, 3) == 0);
  CHECK(picture.dot(1, 9, 3) == 24);

  // Twice the size: a source of half a dot for each.
  for (std::uint32_t line = 0; line < 20; ++line) {
    const std::uint32_t entry = kEntries + line * 16;
    picture.chip->write(entry, 0);
    picture.chip->write(entry + 2, line == 1 ? 0xFFFC : 4); // ahead for the left eye, or for the right
    picture.chip->write(entry + 4, static_cast<std::uint16_t>(line * 4));
    picture.chip->write(entry + 6, 0x100);
    picture.chip->write(entry + 8, 0);
  }
  picture.world(31, {0xE000, 0, 0, 0, 0, 0, 0, 30, 19, 0x8000});
  picture.frames(3);
  CHECK(picture.dot(0, 15, 0) == 24);
  CHECK(picture.dot(0, 16, 0) == 0);
  CHECK(picture.dot(0, 0, 15) == 24);
  CHECK(picture.dot(0, 0, 16) == 0);
  CHECK(picture.dot(1, 11, 0) == 24);
  CHECK(picture.dot(1, 12, 0) == 0);
  CHECK(picture.dot(0, 12, 1) == 0);
  CHECK(picture.dot(1, 15, 1) == 24);
}

TEST_CASE("Virtual Boy picture: beyond a background is its own again, or a character of its choice", "[vboy_vip]") {
  Picture picture;
  picture.chip->write(kMaps, 1);
  picture.world(31, {0xC000, 0, 0, 0, 508, 0, 0, 19, 7, 0, 100});
  picture.frames(3);
  CHECK(picture.dot(0, 3, 0) == 0);
  CHECK(picture.dot(0, 4, 0) == 24);
  picture.chip->write(kMaps + 200, 1);
  picture.world(31, {0xC080});
  picture.chip->write(kMaps, 0);
  picture.frames(3);
  CHECK(picture.dot(0, 3, 0) == 0);
  CHECK(picture.dot(0, 19, 0) == 24);
}

TEST_CASE("Virtual Boy picture: objects, from the group's last to its first", "[vboy_vip]") {
  Picture picture;
  for (std::uint32_t line = 0; line < 8; ++line) {
    picture.chip->write(kCharacters + 32 + line * 2, 0x5555);
  }
  const auto object = [&](std::uint32_t index, std::initializer_list<unsigned> halves) {
    std::uint32_t address = kObjects + index * 8;
    for (const unsigned half : halves) {
      picture.chip->write(address, static_cast<std::uint16_t>(half));
      address += 2;
    }
  };
  object(5, {10, 0xC003, 20, 1});
  object(6, {14, 0xC003, 20, 2});
  object(7, {10, 0x8000, 0xFC, 1}); // half above the picture, for one eye
  object(4, {30, 0xC000, 20, 1});   // the group before
  picture.chip->write(kObjectEnds + 6, 7);
  picture.chip->write(kObjectEnds + 4, 4);
  picture.world(31, {0xF000});
  picture.frames(3);
  CHECK(picture.dot(0, 7, 20) == 24);
  CHECK(picture.dot(0, 14, 20) == 24); // the fifth lies over the sixth
  CHECK(picture.dot(0, 15, 20) == 8);
  CHECK(picture.dot(1, 13, 20) == 24);
  CHECK(picture.dot(1, 12, 20) == 0);
  CHECK(picture.dot(0, 10, 3) == 24);
  CHECK(picture.dot(0, 10, 4) == 0);
  CHECK(picture.dot(1, 10, 3) == 0);
  CHECK(picture.dot(0, 30, 20) == 0);
}

TEST_CASE("Virtual Boy picture: the mirrors' time", "[vboy_vip]") {
  Picture picture;
  picture.frames(1);
  picture.chip->write(kClear, 0xFFFF);
  picture.frames(1);
  // Frame, game, both eyes and the drawing.
  CHECK(picture.chip->read(kPending) == 0x601E);
  CHECK((picture.chip->read(kDisplayStatus) & 0x80) != 0);
  picture.chip->write(kEnabled, 0x0002);
  CHECK(picture.chip->interrupt());
  picture.chip->write(kClear, 0x0002);
  CHECK_FALSE(picture.chip->interrupt());
  picture.chip->advance(159'999);
  CHECK_FALSE(picture.chip->interrupt());
  CHECK((picture.chip->read(kDisplayStatus) & 0x3C) != 0);
  picture.chip->advance(1);
  CHECK(picture.chip->interrupt());
  CHECK((picture.chip->read(kDisplayStatus) & 0x3C) == 0);
  picture.chip->advance(40'000);
  CHECK((picture.chip->read(kDisplayStatus) & 0x80) == 0);
}

TEST_CASE("Virtual Boy picture: the drawing tells how far it is", "[vboy_vip]") {
  Picture picture;
  picture.chip->write(kDrawing, 0x0502); // the sixth row
  picture.chip->write(kBackground, 2);
  picture.frames(1);
  picture.chip->write(kClear, 0xFFFF);
  CHECK((picture.chip->read(kDrawingStatus) & 0x800C) != 0);
  int clocks = 0;
  while ((picture.chip->read(kPending) & 0x2000) == 0 && clocks < VboyVip::kFrameClocks) {
    clocks += picture.chip->clocks_to_event();
    picture.chip->advance(picture.chip->clocks_to_event());
  }
  CHECK((picture.chip->read(kDrawingStatus) >> 8 & 31) == 5);
  picture.frames(1);
  CHECK((picture.chip->read(kPending) & 0x4000) != 0);
  picture.chip->advance(VboyVip::kFrameClocks / 2); // the left eye has seen it
  // A new background comes with the second row.
  CHECK(picture.dot(0, 0, 7) == 0);
  CHECK(picture.dot(0, 0, 8) == 8);
  picture.frames(1);
  CHECK(picture.dot(0, 0, 7) == 8);
}

TEST_CASE("Virtual Boy picture: goes on from its state", "[vboy_vip]") {
  Picture picture;
  picture.chip->write(kMaps, 1);
  picture.world(31, {0xC000, 0, 0, 0, 0, 0, 0, 300, 200});
  picture.chip->advance(VboyVip::kFrameClocks + 33'333);
  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  picture.chip->sync_state(writer);
  Picture other;
  auto reader = vitrine::emu::StateArchive::reader(saved);
  other.chip->sync_state(reader);
  bool same = true;
  for (int step = 0; step < 200; ++step) {
    picture.chip->advance(7'777);
    other.chip->advance(7'777);
    same = same && picture.chip->read(kPending) == other.chip->read(kPending) &&
           picture.chip->read(kDrawingStatus) == other.chip->read(kDrawingStatus);
  }
  CHECK(same);
  CHECK(picture.dot(0, 3, 3) == 24);
  CHECK(other.dot(0, 3, 3) == 24);
}
