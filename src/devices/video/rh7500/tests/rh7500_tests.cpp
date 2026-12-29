// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/rh7500/rh7500.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>

using vitrine::devices::Rh7500;

namespace {

constexpr std::uint32_t kRed = 0xFFFF0000, kGreen = 0xFF00FF00, kYellow = 0xFFFFFF00;

struct Chip {
  Chip() {
    chip->reset(0);
    write(0x51002, 0x7C00);
    write(0x51004, 0x03E0);
    write(0x5B004, 0x60); // both screens, added
  }
  void write(std::uint32_t offset, std::uint16_t value) const { chip->write(offset, value, now); }
  void run_picture() {
    now += Rh7500::kFrameClocks;
    static_cast<void>(chip->run_to(now));
    chip->finish_picture();
  }
  [[nodiscard]] std::uint32_t pixel(int x, int y) const {
    return chip->pixels()[static_cast<std::size_t>(y * (chip->wide() ? Rh7500::kWideWidth : Rh7500::kWidth) + x)];
  }

  std::unique_ptr<Rh7500> chip = std::make_unique<Rh7500>();
  std::int64_t now = 0;
};

} // namespace

TEST_CASE("RH-7500: a bitmap, a tile and an object on two screens", "[rh7500]") {
  Chip board;
  // Bitmap 0 of 8 bits on screen A, 100 pixels wide from column 16
  board.write(0x59010, 16);
  board.write(0x59020, 99);
  board.write(0x59028, 0xDF);
  board.write(0x59030, 1);
  board.chip->bitmap()[5 * 256 + 3] = 1;
  // Map 0 with a tile of 8 by 8, which lies on screen B
  board.write(0x5A000, 0x0001);
  for (std::uint32_t place = 0; place < 0x2000; place += 2) {
    board.write(0x40000 + place, 0x0800);
  }
  board.write(0x40000 + 2, 0x0801);
  board.write(0x42000 + 32 + 4 * 2, 0x0200); // its third row has a pixel in column 1
  // An object in column 40 of row 100, on screen A
  board.write(0x50000, 0x0164);
  board.write(0x50002, 0x0028);
  board.write(0x5B002, 0x2245);
  board.run_picture();
  board.run_picture();
  CHECK(board.pixel(19, 5) == kRed);
  CHECK(board.pixel(18, 5) == 0xFF000000);
  CHECK(board.pixel(9, 2) == kGreen);
  CHECK(board.pixel(41, 102) == kGreen);
  // Both at one place add up.
  board.chip->bitmap()[2 * 256 + 0] = 1;
  board.write(0x59010, 9);
  board.run_picture();
  board.run_picture();
  CHECK(board.pixel(9, 2) == kYellow);
  // Side by side
  board.write(0x5B000, 3);
  board.run_picture();
  CHECK(board.chip->wide());
  CHECK(board.pixel(18, 2) == kRed);
  CHECK(board.pixel(19, 2) == kGreen);
}

TEST_CASE("RH-7500: a picture's lines, its pause and the compared column", "[rh7500]") {
  Chip board;
  constexpr int kColumn = 10, kRow = 20;
  board.write(0x5C002, kColumn);
  board.write(0x5C004, kRow);
  board.write(0x5C000, 0x82 | 0x20 | 0x04);
  board.write(0x58008, 1);
  int pauses = 0;
  int compared = 0;
  std::int64_t low = 0;
  for (std::int64_t due = board.chip->due(); due < Rh7500::kFrameClocks; due = board.chip->due()) {
    const bool was_low = board.chip->raster_low();
    const Rh7500::Events events = board.chip->run_to(due);
    low += was_low ? due - board.now : 0;
    board.now = due;
    pauses += events.pause ? 1 : 0;
    if (events.compared) {
      ++compared;
      CHECK(board.chip->read(0x58002, due) == kColumn + 1);
      CHECK(board.chip->read(0x58004, due) == kRow);
    }
  }
  CHECK(pauses == 1);
  CHECK(compared == 1);
  CHECK(low / 1019 >= 38); // the 39 lines beside the picture, but for the first clocks
  CHECK(low / 1019 <= 39);
}
