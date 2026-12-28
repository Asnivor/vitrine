// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/vic3/vic3.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <vector>

namespace {

using vitrine::devices::Vic3;

constexpr std::uint16_t kBlack = 0x000, kWhite = 0xFFF, kRed = 0xF00;
constexpr std::size_t kColourRam = 0xF800;  // in bank 1

struct Board {
  std::vector<std::uint8_t> bank0 = std::vector<std::uint8_t>(0x10000);
  std::vector<std::uint8_t> bank1 = std::vector<std::uint8_t>(0x10000);
  std::vector<std::uint8_t> characters = std::vector<std::uint8_t>(0x1000);
  Vic3 vic;

  explicit Board(bool pal = false) : vic(pal) {
    vic.reset();
    vic.set_bus({bank0.data(), bank1.data(), characters.data(), nullptr});
    // the C64's screen: text at $0400, the characters in ROM, 40 columns, 25 rows, white on black, a red border
    vic.write(0x11, 0x1B);
    vic.write(0x16, 0x08);
    vic.write(0x18, 0x14);
    vic.write(0x20, 2);
    vic.write(0x21, 0);
    std::fill_n(bank1.begin() + static_cast<std::ptrdiff_t>(kColourRam), 0x800, std::uint8_t{1});
  }
  void new_mode() {
    vic.write(0x2F, 0xA5);
    vic.write(0x2F, 0x96);
  }
  void frames(int count) {
    while (count > 0) {
      vic.tick();
      count -= vic.take_frame_done() ? 1 : 0;
    }
  }
  // The row and the half dot of the picture's first dot: where the first white is.
  struct Place {
    int row = -1, x = -1;
  };
  [[nodiscard]] Place find(std::uint16_t colour) const {
    for (int row = 0; row < vic.rows(); ++row) {
      const auto line = vic.row(0, row, false);
      const auto at = std::ranges::find(line, colour);
      if (at != line.end()) {
        return {row, static_cast<int>(at - line.begin())};
      }
    }
    return {};
  }
  [[nodiscard]] long count(std::uint16_t colour) const {
    long total = 0;
    for (int row = 0; row < vic.rows(); ++row) {
      total += std::ranges::count(vic.row(0, row, false), colour);
    }
    return total;
  }
};

} // namespace

TEST_CASE("VIC-III: a field's length, and the processor's share of it", "[c65][vic3]") {
  for (const bool pal : {false, true}) {
    Board board(pal);
    board.frames(1);
    long cycles = 0, slow = 0, fast = 0;
    while (!board.vic.take_frame_done()) {
      board.vic.tick();
      ++cycles;
      slow += board.vic.cpu_cycle(false) ? 1 : 0;
      fast += board.vic.cpu_cycle(true) ? 1 : 0;
    }
    const long lines = pal ? 312 : 262;
    CHECK(cycles == lines * (pal ? 908 : 910) / 4);
    CHECK(slow == lines * 65);
    // Each of 40 cells takes two cycles, on every one of the 200 lines, and each line's refresh six.
    CHECK(fast == cycles - lines * 6 - 200L * 40 * 2);
  }
}

TEST_CASE("VIC-III: characters stand where the C64's do, 320 dots by 200", "[c65][vic3]") {
  Board board;
  std::fill_n(board.characters.begin() + 8, 8, std::uint8_t{0xFF});  // character 1: solid
  std::fill_n(board.bank0.begin() + 0x400, 1000, std::uint8_t{1});
  board.frames(2);
  CHECK(board.count(kWhite) == 640L * 200);
  const auto start = board.find(kWhite);
  CHECK(board.find(kRed).row == 0);
  // one character, one dot of it: two half dots at the same place
  std::fill_n(board.bank0.begin() + 0x400, 1000, std::uint8_t{0});
  board.bank0[0x400] = 1;
  std::fill_n(board.characters.begin() + 8, 8, std::uint8_t{0});
  board.characters[8] = 0x80;
  board.frames(2);
  CHECK(board.count(kWhite) == 2);
  CHECK(board.find(kWhite).row == start.row);
  CHECK(board.find(kWhite).x == start.x);
}

TEST_CASE("VIC-III: the new registers need their keys", "[c65][vic3]") {
  Board board;
  CHECK(board.vic.read(0x31) == 0xFF);
  board.vic.write(0x31, 0x40);
  CHECK_FALSE(board.vic.fast());
  board.vic.write(0x2F, 0xA5);
  board.vic.write(0x2F, 0x95);
  CHECK_FALSE(board.vic.new_mode());
  board.new_mode();
  CHECK(board.vic.new_mode());
  board.vic.write(0x31, 0x40);
  CHECK(board.vic.fast());
  board.vic.write(0x2F, 0);
  CHECK_FALSE(board.vic.new_mode());
}

TEST_CASE("VIC-III: 80 columns take half dots and the slow processor's cycles", "[c65][vic3]") {
  Board board;
  board.new_mode();
  std::fill_n(board.bank0.begin() + 0x400, 0x800, std::uint8_t{0});
  board.bank0[0x400] = 1;
  board.characters[8] = 0x80;
  board.frames(2);
  const int left = board.find(kWhite).x;
  board.vic.write(0x31, 0x80);
  board.vic.write(0x16, 0x09);  // they come a dot early
  board.frames(2);
  CHECK(board.count(kWhite) == 1);
  CHECK(board.find(kWhite).x == left + 64 * 8);  // the matrix is at $0000 now, so $0400 is row 12, column 64
  std::fill_n(board.characters.begin() + 8, 8, std::uint8_t{0xFF});
  board.frames(2);
  CHECK(board.count(kWhite) == 8L * 8);
}

TEST_CASE("VIC-III: the palette's RAM", "[c65][vic3]") {
  Board board;
  board.new_mode();
  board.vic.write(0x30, 0x04);  // the RAM in place of the sixteen fixed colours
  board.vic.write_palette(0, 2, 0x03);
  board.vic.write_palette(1, 2, 0x0A);
  board.vic.write_palette(2, 2, 0x07);
  board.frames(2);
  CHECK(board.find(0x3A7).row == 0);
}

TEST_CASE("VIC-III: a bitplane, and the translator's address in it", "[c65][vic3]") {
  Board board;
  board.new_mode();
  board.vic.write(0x30, 0x04);
  board.vic.write_palette(0, 0, 0);
  board.vic.write_palette(1, 0, 0);
  board.vic.write_palette(2, 0, 0);
  board.vic.write_palette(0, 1, 15);
  board.vic.write_palette(1, 1, 15);
  board.vic.write_palette(2, 1, 15);
  board.vic.write(0x31, 0x10);
  board.vic.write(0x32, 0x01);  // plane 0 alone
  board.vic.write(0x33, 0x04);  // at $4000 of bank 0
  // the byte ten along and twenty down, set through the translator
  board.vic.write(0x3C, 10);
  board.vic.write(0x3D, 20);
  const auto address = board.vic.translated_address(0);
  CHECK(address >= 0x4000);
  CHECK(address < 0x6000);
  board.bank0[address] = 0xF0;
  board.frames(2);
  CHECK(board.count(kWhite) == 8);  // four dots
  const auto place = board.find(kWhite);
  std::ranges::fill(board.bank0, std::uint8_t{0});
  board.vic.write(0x3C, 0);
  board.vic.write(0x3D, 0);
  board.bank0[board.vic.translated_address(0)] = 0xF0;
  board.frames(2);
  const auto corner = board.find(kWhite);
  CHECK(place.row - corner.row == 20);
  CHECK(place.x - corner.x == 10 * 16);
}

TEST_CASE("VIC-III: sprites and what they touch", "[c65][vic3]") {
  Board board;
  board.vic.write(0x20, 0);
  board.bank0[0x7F8] = 0x20;  // at $0800
  board.bank0[0x7F9] = 0x20;
  std::fill_n(board.bank0.begin() + 0x800, 63, std::uint8_t{0xFF});
  board.vic.write(0x15, 0x01);
  board.vic.write(0x00, 100);
  board.vic.write(0x01, 100);
  board.vic.write(0x27, 1);
  board.frames(2);
  CHECK(board.count(kWhite) == 24L * 2 * 21);
  CHECK(board.vic.read(0x1E) == 0);
  // the first one's left edge: dot 24 is the text's
  std::ranges::fill(board.bank0, std::uint8_t{0});
  board.vic.write(0x15, 0x00);
  board.bank0[0x400] = 1;
  board.characters[8] = 0x80;
  board.frames(2);
  const int text = board.find(kWhite).x;
  std::fill_n(board.bank0.begin() + 0x800, 63, std::uint8_t{0xFF});
  board.bank0[0x400] = 0;
  board.bank0[0x7F8] = 0x20;
  board.bank0[0x7F9] = 0x20;
  board.vic.write(0x15, 0x03);
  board.vic.write(0x02, 110);
  board.vic.write(0x03, 110);
  board.vic.write(0x28, 1);
  (void)board.vic.read(0x1E);
  board.frames(2);
  CHECK(board.find(kWhite).x == text + (100 - 24) * 2);
  CHECK(board.vic.read(0x1E) == 0x03);
  CHECK(board.vic.read(0x1F) == 0);
}

TEST_CASE("VIC-III: the raster's interrupt", "[c65][vic3]") {
  Board board;
  board.vic.write(0x12, 100);
  board.vic.write(0x19, 0x0F);
  board.vic.write(0x1A, 0x01);
  board.frames(1);
  board.vic.write(0x19, 0x0F);
  while (!board.vic.irq()) {
    board.vic.tick();
  }
  CHECK(board.vic.raster() == 100);
  CHECK((board.vic.read(0x19) & 0x81) == 0x81);
  board.vic.write(0x19, 0x01);
  CHECK_FALSE(board.vic.irq());
}

TEST_CASE("VIC-III: reset restores its visible register defaults", "[c65][vic3]") {
  Board board;
  board.vic.reset();
  CHECK(board.vic.read(0x11) == 0x00);
  CHECK(board.vic.read(0x12) == 0x00);
  CHECK(board.vic.read(0x18) == 0x01);
  CHECK(board.vic.read(0x19) == 0x70);
  CHECK(board.vic.read(0x1A) == 0xF0);
  CHECK(board.vic.read(0x20) == 0xF0);
  CHECK(board.vic.read(0x2F) == 0xFF);
  CHECK(board.vic.read(0x31) == 0xFF);
}

TEST_CASE("VIC-III: a falling light pen edge latches coordinates and raises IRQ", "[c65][vic3]") {
  Board board;
  board.vic.write(0x1A, 0x08);
  board.vic.set_light_pen(false);
  CHECK(board.vic.read(0x13) == 0);
  CHECK(board.vic.read(0x14) == 0);
  CHECK((board.vic.read(0x19) & 0xF8) == 0xF8);
  CHECK(board.vic.irq());
  board.vic.write(0x19, 0x08);
  CHECK_FALSE(board.vic.irq());
  // A pen edge is taken once until the line's light pen latch is cleared.
  board.vic.set_light_pen(true);
  board.vic.set_light_pen(false);
  CHECK_FALSE(board.vic.irq());
}

TEST_CASE("VIC-III: sprite X positions use the ninth position bit", "[c65][vic3]") {
  Board board;
  board.vic.write(0x00, 0xFF);
  board.vic.write(0x10, 0x01);
  CHECK(board.vic.read(0x00) == 0xFF);
  CHECK(board.vic.read(0x10) == 0x01);
  board.vic.write(0x00, 0x00);
  CHECK(board.vic.read(0x00) == 0x00);
  CHECK(board.vic.read(0x10) == 0x01);
  board.vic.write(0x10, 0x00);
  CHECK(board.vic.read(0x10) == 0x00);
}

TEST_CASE("VIC-III: a mid-sprite savestate continues the same sprite arm", "[c65][vic3]") {
  Board board;
  board.vic.write(0x01, 100);
  board.vic.write(0x15, 0x01);
  while (board.vic.raster() != 98) {
    board.vic.tick();
  }
  std::vector<std::byte> saved;
  {
    auto ar = vitrine::emu::StateArchive::writer(saved);
    board.vic.sync_state(ar);
  }

  Board restored;
  {
    auto ar = vitrine::emu::StateArchive::reader(saved);
    restored.vic.sync_state(ar);
  }
  for (int cycle = 0; cycle < 910; ++cycle) {
    board.vic.tick();
    restored.vic.tick();
    if (cycle % 50 == 0) {
      CHECK(board.vic.raster() == restored.vic.raster());
      CHECK(board.vic.read(0x15) == restored.vic.read(0x15));
      CHECK(board.vic.read(0x1E) == restored.vic.read(0x1E));
    }
  }
  CHECK(board.vic.raster() == restored.vic.raster());
  CHECK(board.vic.read(0x15) == 0x01);
  CHECK(restored.vic.read(0x15) == 0x01);
}

TEST_CASE("VIC-III: the palette's RAM stays through a reset, and is empty when the power comes on", "[c65][vic3]") {
  constexpr int kEntry = 2;  // the border's
  constexpr std::uint16_t kGreen = 0x0F0;
  Board board;
  const auto border = [&] {
    board.new_mode();
    board.vic.write(0x30, 0x04);  // the first sixteen colours from the RAM
    board.vic.write(0x20, kEntry);
    board.frames(3);
    return board.vic.row(0, 0, false)[0];
  };
  board.vic.write_palette(1, kEntry, 0x0F);
  CHECK(border() == kGreen);
  board.vic.reset();
  CHECK(border() == kGreen);
  board.vic.power_on();
  CHECK(border() == kBlack);
}

TEST_CASE("VIC-III: reset restores its visible registers and clears its interrupts", "[c65][vic3]") {
  Board board;
  board.new_mode();
  board.vic.write(0x11, 0x3B);
  board.vic.write(0x12, 0xFF);
  board.vic.write(0x15, 0xFF);
  board.vic.write(0x19, 0x0F);
  board.vic.write(0x1A, 0x0F);
  board.vic.write(0x31, 0xFF);

  board.vic.reset();

  CHECK(board.vic.control_a() == 0);
  CHECK(board.vic.fast() == false);
  CHECK(board.vic.new_mode() == false);
  // Reset leaves raster 0 in $D012.
  CHECK(board.vic.read(0x11) == 0);
  CHECK(board.vic.read(0x12) == 0);
  CHECK(board.vic.read(0x15) == 0);
  CHECK(board.vic.read(0x19) == 0x70);
  CHECK(board.vic.read(0x1A) == 0xF0);
}

TEST_CASE("VIC-III: reading a collision latch clears only that latch", "[c65][vic3]") {
  Board board;
  board.vic.write(0x20, 0);
  board.bank0[0x7F8] = 0x20;
  board.bank0[0x7F9] = 0x20;
  std::fill_n(board.bank0.begin() + 0x800, 63, std::uint8_t{0xFF});
  board.vic.write(0x15, 0x03);
  board.vic.write(0x00, 100);
  board.vic.write(0x01, 100);
  board.vic.write(0x02, 100);
  board.vic.write(0x03, 100);
  board.vic.write(0x27, 1);
  board.vic.write(0x28, 1);
  board.frames(2);

  CHECK(board.vic.read(0x1E) == 0x03);
  CHECK(board.vic.read(0x1E) == 0);
  CHECK(board.vic.read(0x1F) == 0);
}

TEST_CASE("VIC-III: a sprite savestate resumes its sprite fetch midway", "[c65][vic3]") {
  Board first;
  first.vic.write(0x20, 0);
  first.bank0[0x7F8] = 0x20;
  std::fill_n(first.bank0.begin() + 0x800, 63, std::uint8_t{0xFF});
  first.vic.write(0x15, 0x01);
  first.vic.write(0x00, 100);
  first.vic.write(0x01, 100);
  first.vic.write(0x27, 1);
  while (first.vic.raster() != 100) {
    first.vic.tick();
  }
  for (int i = 0; i < 220; ++i) {
    first.vic.tick();
  }

  std::vector<std::byte> saved;
  {
    auto ar = vitrine::emu::StateArchive::writer(saved);
    first.vic.sync_state(ar);
  }

  Board second;
  second.bank0 = first.bank0;
  second.bank1 = first.bank1;
  second.characters = first.characters;
  second.vic.set_bus({second.bank0.data(), second.bank1.data(), second.characters.data(), nullptr});
  {
    auto ar = vitrine::emu::StateArchive::reader(saved);
    second.vic.sync_state(ar);
  }

  for (int i = 0; i < 120; ++i) {
    first.vic.tick();
    second.vic.tick();
  }
  CHECK(second.vic.raster() == first.vic.raster());
  CHECK(second.vic.read(0x1E) == first.vic.read(0x1E));
  CHECK(second.vic.read(0x1F) == first.vic.read(0x1F));
}
