// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/um6618/um6618.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>

using vitrine::devices::Um6618;

namespace {

constexpr unsigned kDepths = 0xF8;

// Each colour's red, green and blue say its number, so that a dot can be read back.
struct Screen {
  std::unique_ptr<Um6618> chip = std::make_unique<Um6618>();

  Screen() {
    chip->power_on();
    for (unsigned color = 0; color < Um6618::kColors; ++color) {
      chip->colors()[color] = static_cast<std::uint16_t>(color & 0x1F) | static_cast<std::uint16_t>(color >> 5 << 5);
    }
  }
  void put(std::uint32_t at, std::initializer_list<unsigned> words) const {
    for (const unsigned word : words) {
      chip->memory()[at++] = static_cast<std::uint16_t>(word);
    }
  }
  void set(unsigned index, std::initializer_list<unsigned> words) const {
    for (const unsigned word : words) {
      chip->write(index++, static_cast<std::uint16_t>(word));
    }
  }
  // A whole tile of 4 bits a dot, in one colour
  void fill_tile(std::uint32_t tile, unsigned color) const {
    for (std::uint32_t word = 0; word < 16; ++word) {
      chip->memory()[tile * 16 + word] = static_cast<std::uint16_t>(color * 0x1111);
    }
  }
  void draw(int lines = 1) const {
    for (int line = 0; line < lines; ++line) {
      chip->begin_line(line);
    }
  }
  [[nodiscard]] unsigned color(int x, int y = 0) const {
    const std::uint32_t shown = chip->pixels()[y * Um6618::kMaxWidth + x];
    return (shown >> 19 & 0x1F) | (shown >> 11 & 0x1F) << 5;
  }
};

} // namespace

TEST_CASE("UM6618: the beam's place and the frame's two sizes", "[um6618]") {
  const Screen screen;
  screen.set(Um6618::kMode, {0x0200});
  screen.chip->begin_line(0);
  CHECK(screen.chip->width() == 256);
  CHECK(screen.chip->height() == 224);
  CHECK(screen.chip->read(Um6618::kColumn, 1000) == 100);
  CHECK(screen.chip->read(Um6618::kStatus, 0) == 0x0002);
  screen.set(Um6618::kMode, {0x0100});
  screen.chip->begin_line(0);
  CHECK(screen.chip->width() == 320);
  CHECK(screen.chip->height() == 240);
  CHECK(screen.chip->read(Um6618::kColumn, 1000) == 125);
  CHECK(screen.chip->read(Um6618::kColumn, 3130) == 391);
  CHECK(screen.chip->read(Um6618::kStatus, 0) == 0);
  screen.chip->begin_line(240);
  CHECK(screen.chip->read(Um6618::kStatus, 0) == 0x8000);
  CHECK(screen.chip->read(Um6618::kLine, 0) == 240);
}

TEST_CASE("UM6618: a tilemap turns its tiles, moves and ends", "[um6618]") {
  const Screen screen;
  screen.set(kDepths, {1});
  screen.set(Um6618::kMode, {0x0080});
  screen.put(16, {0x1234, 0x5678}); // tile 1's first line
  screen.put(0x8000, {0x2001, 0x2801});
  screen.set(0x80, {0x0020, 0, 0, 0, 0x4000, 0});
  screen.draw();
  CHECK(screen.color(0) == 0x21);
  CHECK(screen.color(7) == 0x28);
  CHECK(screen.color(8) == 0x28);
  CHECK(screen.color(15) == 0x21);
  CHECK(screen.color(16) == 0);
  screen.set(0x82, {0x07FC}); // four to the right
  screen.draw();
  CHECK(screen.color(4) == 0x21);
  screen.set(0x80, {0}); // it doesn't go round
  screen.draw();
  CHECK(screen.color(3) == 0);
  CHECK(screen.color(4) == 0x21);
}

TEST_CASE("UM6618: a sprite's sizes", "[um6618]") {
  const Screen screen;
  screen.fill_tile(1, 3);
  screen.set(Um6618::kMode, {0x0008});
  screen.set(0x10, {0x4000});
  const auto extent = [&](unsigned place, unsigned across) {
    screen.put(0x8000, {place, 0, across, 0x8001});
    screen.draw(32);
    int width = 0;
    int height = 0;
    while (screen.color(width) != 0) {
      ++width;
    }
    while (screen.color(0, height) != 0) {
      ++height;
    }
    return width * 100 + height;
  };
  CHECK(extent(2U << 13, 5U << 11) == 808);
  CHECK(extent(1U << 13, 2U << 11) == 1616);
  CHECK(extent(0, 0) == 4824);
  CHECK(extent(4U << 13, 11U << 11) == 404);
}

TEST_CASE("UM6618: the mixer's priorities, and layers that add", "[um6618]") {
  const Screen screen;
  screen.fill_tile(1, 3);
  screen.fill_tile(2, 4);
  screen.set(kDepths, {1});
  screen.put(0x8000, {0x1001});
  screen.put(0x9000, {0x2002});
  screen.set(0x80, {0x4020, 0, 0, 0, 0x4000, 0}); // priority 2
  screen.set(0x90, {0x2020, 0, 0, 0, 0x4800, 0}); // 1
  screen.set(Um6618::kMode, {0x00C0});
  screen.draw();
  CHECK(screen.color(0) == 0x24);
  screen.set(0x90, {0x2060});
  screen.draw();
  CHECK(screen.color(0) == 0x37);

  // A sprite before the layer behind, and through the one that adds
  screen.fill_tile(3, 5);
  screen.set(0x10, {0x5000});
  screen.put(0xA000, {2U << 13, 0, 5U << 11 | 2U << 9, 0x8003});
  screen.set(Um6618::kMode, {0x00C8});
  screen.draw();
  CHECK(screen.color(0) == 0x24 + 0x85);
  screen.put(0xA002, {5U << 11}); // before all
  screen.draw();
  CHECK(screen.color(0) == 0x85);
}

TEST_CASE("UM6618: a window from a table", "[um6618]") {
  const Screen screen;
  screen.set(Um6618::kMode, {0x0002});
  screen.set(0xE8, {0x0031, 0x4000, 2, 0});
  screen.put(0x8000, {4, 9});
  screen.draw();
  CHECK(screen.color(5) == 0);
  CHECK(screen.color(6) == 0x31);
  CHECK(screen.color(10) == 0x31);
  CHECK(screen.color(11) == 0);
  screen.set(0xE8, {0x0831});
  screen.draw();
  CHECK(screen.color(5) == 0x31);
  CHECK(screen.color(6) == 0);
}
