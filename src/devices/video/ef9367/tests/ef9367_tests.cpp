// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/ef9367/ef9367.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <set>
#include <utility>

using vitrine::devices::Ef9367;

namespace {

struct Board {
  std::set<std::pair<int, int>> dots;
  int fills = 0;
  std::pair<int, int> accessed{-1, -1};

  void gdp_plot(int x, int y, bool pen) {
    if (pen) {
      dots.emplace(x, y);
    } else {
      dots.erase({x, y});
    }
  }
  void gdp_fill(bool) {
    dots.clear();
    ++fills;
  }
  void gdp_access(int x, int y) { accessed = {x, y}; }
};

struct Plotter {
  std::array<std::uint8_t, Ef9367::kFontBytes> font{};
  Board board;
  Ef9367 chip{font};
  std::int64_t time = 0;

  Plotter() {
    chip.reset();
    write(1, 0x03); // the pen, and down
  }
  void write(int reg, int value) { chip.write(reg, static_cast<std::uint8_t>(value), board); }
  void move(int x, int y) {
    write(8, x >> 8);
    write(9, x);
    write(10, y >> 8);
    write(11, y);
  }
  [[nodiscard]] int x() const { return chip.peek(8) << 8 | chip.peek(9); }
  [[nodiscard]] int y() const { return chip.peek(10) << 8 | chip.peek(11); }
  [[nodiscard]] bool ready() const { return (chip.peek(0) & 0x04) != 0; }
  void wait() {
    while (!ready()) {
      chip.run_to(++time);
    }
  }
};

} // namespace

TEST_CASE("EF9367: lines by the registers, with both ends drawn", "[ef9367]") {
  Plotter plotter;
  plotter.move(10, 20);
  plotter.write(5, 4);
  plotter.write(7, 2);
  plotter.write(0, 0x11); // to the right and up
  CHECK(plotter.board.dots.size() == 5);
  CHECK(plotter.board.dots.contains({10, 20}));
  CHECK(plotter.board.dots.contains({14, 22}));
  CHECK(plotter.x() == 14);
  CHECK(plotter.y() == 22);
  plotter.write(0, 0x17); // and back
  CHECK(plotter.x() == 10);
  CHECK(plotter.y() == 20);
}

TEST_CASE("EF9367: short lines in the command, the eraser and the pen up", "[ef9367]") {
  Plotter plotter;
  plotter.move(100, 100);
  plotter.write(0, 0xE0); // three to the right
  CHECK(plotter.board.dots.size() == 4);
  CHECK(plotter.x() == 103);
  plotter.write(0, 0x01);
  plotter.write(0, 0xE6); // three to the left, erasing
  CHECK(plotter.board.dots.empty());
  plotter.write(0, 0x00);
  plotter.write(0, 0x03);
  plotter.write(0, 0xE0);
  CHECK(plotter.board.dots.empty());
  CHECK(plotter.x() == 103);
}

TEST_CASE("EF9367: a dotted line", "[ef9367]") {
  Plotter plotter;
  plotter.write(2, 1); // two on, two off
  plotter.write(5, 7);
  plotter.write(0, 0x10);
  CHECK(plotter.board.dots == std::set<std::pair<int, int>>{{0, 0}, {1, 0}, {4, 0}, {5, 0}});
}

TEST_CASE("EF9367: characters from its font, in any size", "[ef9367]") {
  Plotter plotter;
  plotter.font[5 * ('A' - 0x20)] = 0x80; // the first dot of the letter
  plotter.move(0, 0);
  plotter.write(3, 0x11);
  plotter.write(0, 'A');
  CHECK(plotter.board.dots.size() == 1);
  CHECK(plotter.x() == 6);

  plotter.board.dots.clear();
  plotter.move(0, 0);
  plotter.write(3, 0x32); // three across, two up
  plotter.write(0, 'A');
  CHECK(plotter.board.dots.size() == 6);
  CHECK(plotter.x() == 18);

  plotter.board.dots.clear();
  plotter.move(0, 0);
  plotter.write(3, 0x11);
  plotter.write(0, 0x0A); // the 5 by 8 block
  CHECK(plotter.board.dots.size() == 40);
}

TEST_CASE("EF9367: a drawing takes a clock for each dot, and longer under the picture", "[ef9367]") {
  Plotter plotter;
  plotter.write(1, 0x07); // the high-speed mode, which shows nothing
  CHECK_FALSE(plotter.chip.showing());
  plotter.write(5, 255);
  plotter.write(0, 0x10);
  CHECK_FALSE(plotter.ready());
  plotter.wait();
  CHECK(plotter.time >= 255);
  CHECK(plotter.time < 270);

  plotter.write(1, 0x03);
  plotter.time = Ef9367::kClocksPerLine * Ef9367::k50Hz.all / 2;
  plotter.chip.run_to(plotter.time);
  const auto start = plotter.time;
  plotter.write(0, 0x16);
  plotter.wait();
  CHECK(plotter.time - start > 2 * 255);
}

TEST_CASE("EF9367: clearing, and the memory's cycle for the machine", "[ef9367]") {
  Plotter plotter;
  plotter.move(300, 40);
  plotter.write(0, 0x0F);
  CHECK(plotter.board.accessed == std::pair{300, 40});
  plotter.write(0, 0x06);
  CHECK(plotter.board.fills == 1);
  CHECK(plotter.x() == 0);
  plotter.wait();
  CHECK(plotter.time >= Ef9367::kClocksPerLine * Ef9367::k50Hz.all / 2);
}

TEST_CASE("EF9367: outside the picture nothing is drawn, unless it goes round", "[ef9367]") {
  Plotter plotter;
  plotter.move(1022, 0);
  plotter.write(5, 3);
  plotter.write(0, 0x10);
  CHECK(plotter.board.dots == std::set<std::pair<int, int>>{{1022, 0}, {1023, 0}});
  CHECK((plotter.chip.peek(0) & 0x08) != 0);
  plotter.write(1, 0x0B);
  plotter.move(1022, 0);
  plotter.write(0, 0x10);
  CHECK(plotter.board.dots.contains({1, 0}));
}
