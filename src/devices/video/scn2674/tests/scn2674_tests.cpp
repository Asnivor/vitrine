// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/scn2674/scn2674.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <string>

using vitrine::devices::Scn2674;
using vitrine::devices::Scn2674Character;

namespace {

struct Board {
  std::array<std::uint16_t, 0x4000> memory{};
  std::string shown;
  Scn2674Character last;
  int cursor_column = -1;

  std::uint16_t avdc_read(std::uint16_t address) const { return memory[address]; }
  void avdc_write(std::uint16_t address, std::uint16_t value) { memory[address] = value; }
  void avdc_character(int column, int, const Scn2674Character& character) {
    shown += static_cast<char>(character.code);
    last = character;
    cursor_column = character.cursor ? column : cursor_column;
  }
};

struct Screen {
  Board board;
  Scn2674 chip;

  // Four rows of eight characters, four lines each.
  explicit Screen(bool table = false) {
    chip.reset();
    chip.write(1, 0x00, board);
    chip.write(1, 0x10, board);
    for (const int value : {0x18, 0x20, table ? 0x89 : 0x09, 0x00, 0x03, 0x07, 0x03, 0x03, 0x00, 0x00, 0, 0, 0, 0, 0}) {
      chip.write(0, static_cast<std::uint8_t>(value), board);
    }
  }
  void command(int value) { chip.write(1, static_cast<std::uint8_t>(value), board); }
  void address(int reg, int value) {
    chip.write(reg, static_cast<std::uint8_t>(value), board);
    chip.write(reg + 1, static_cast<std::uint8_t>(value >> 8), board);
  }
  std::string line() {
    board.shown.clear();
    board.cursor_column = -1;
    chip.start_line(board);
    return board.shown;
  }
  void lines(int count) {
    for (int n = 0; n < count; ++n) {
      chip.start_line(board);
      chip.end_line(board);
    }
  }
  void text(int at, const std::string& characters) {
    for (const char c : characters) {
      board.memory[static_cast<std::size_t>(at++)] = static_cast<std::uint8_t>(c);
    }
  }
  // Runs to the end of a frame, so that the next line is the first of one.
  void frame() {
    do {
      lines(1);
    } while (chip.line() != 0);
    lines(chip.total_lines() - 1);
  }
};

} // namespace

TEST_CASE("SCN2674: characters go through the latch to the cursor's place", "[scn2674]") {
  Screen screen;
  screen.address(4, 0x0123);
  screen.chip.write_character('A');
  screen.chip.write_attributes(0x40);
  screen.command(0xAB); // write at the cursor and step it
  CHECK(screen.board.memory[0x123] == 0x4041);
  CHECK(screen.chip.cursor_address() == 0x124);
  CHECK((screen.chip.read(1) & Scn2674::kReadyFlag) != 0);

  screen.address(4, 0x0123);
  screen.chip.write_character(0);
  screen.command(0xAC); // read at the cursor
  CHECK(screen.chip.character() == 'A');
  CHECK(screen.chip.attributes() == 0x40);
}

TEST_CASE("SCN2674: a command waits for the blanking while the picture is drawn", "[scn2674]") {
  Screen screen;
  screen.command(0x29); // the display on, from the next line
  screen.frame();
  screen.line();
  screen.address(4, 0x0200);
  screen.chip.write_character('B');
  screen.command(0xAB);
  CHECK(screen.board.memory[0x200] == 0);
  CHECK((screen.chip.read(1) & Scn2674::kReadyFlag) == 0);
  screen.chip.end_line(screen.board);
  CHECK(screen.board.memory[0x200] == 'B');
  CHECK((screen.chip.read(1) & Scn2674::kReadyFlag) != 0);
}

TEST_CASE("SCN2674: a block write goes up to the pointer", "[scn2674]") {
  Screen screen;
  screen.command(0x1A); // the pointer's registers
  screen.chip.write(0, 0x40, screen.board);
  screen.chip.write(0, 0x01, screen.board);
  screen.address(4, 0x0100);
  screen.chip.write_character(' ');
  screen.command(0xBB);
  screen.lines(40);
  CHECK(screen.board.memory[0x0FF] == 0);
  CHECK(screen.board.memory[0x100] == ' ');
  CHECK(screen.board.memory[0x140] == ' ');
  CHECK(screen.board.memory[0x141] == 0);
}

TEST_CASE("SCN2674: rows follow one another, with the cursor in its place", "[scn2674]") {
  Screen screen;
  screen.text(0x10, "FIRST   SECOND  ");
  screen.address(2, 0x0010);
  screen.address(4, 0x001A);
  screen.command(0x39); // the display and the cursor
  screen.frame();
  CHECK(screen.line() == "FIRST   ");
  screen.lines(3);
  CHECK(screen.line() == "SECOND  ");
  CHECK(screen.board.cursor_column == 2);
  CHECK(screen.chip.line() == 4);
}

TEST_CASE("SCN2674: a table names each row's address, afresh each frame", "[scn2674]") {
  Screen screen(true);
  screen.text(0x100, "UPPER   ");
  screen.text(0x200, "LOWER   ");
  screen.board.memory[0x40] = 0x00;
  screen.board.memory[0x41] = 0x02;
  screen.board.memory[0x42] = 0x00;
  screen.board.memory[0x43] = 0x01;
  screen.address(6, 0x0040);
  screen.command(0x29);
  screen.frame();
  for (int frame = 0; frame < 2; ++frame) {
    CHECK(screen.line() == "LOWER   ");
    screen.lines(3);
    CHECK(screen.line() == "UPPER   ");
    screen.lines(screen.chip.total_lines() - 5);
  }
}

TEST_CASE("SCN2674: the vertical blanking's interrupt, by the mask", "[scn2674]") {
  Screen screen;
  screen.frame();
  screen.command(0x5F);
  screen.lines(screen.chip.active_lines());
  CHECK_FALSE(screen.chip.interrupt());
  screen.lines(1);
  CHECK((screen.chip.read(1) & Scn2674::kVerticalBlank) != 0);
  CHECK_FALSE(screen.chip.interrupt());

  screen.command(0x50);
  screen.command(0x70);
  screen.frame();
  screen.lines(screen.chip.active_lines() + 1);
  CHECK(screen.chip.interrupt());
  screen.command(0x50);
  CHECK_FALSE(screen.chip.interrupt());
}

TEST_CASE("SCN2674: a smooth scroll starts a region's first row lower, and ends it with part of a further one",
          "[scn2674]") {
  Screen screen;
  screen.text(0x00, "A       B       C       D       ");
  screen.text(0x80, "STATUS          ");
  screen.address(6, 0x8080); // the second split goes to the status line
  screen.command(0x1C);
  screen.chip.write(0, 0x80, screen.board);     // the region is rows 0
  screen.chip.write(0, 0x80 | 1, screen.board); // and 1
  screen.chip.write(0, 0x03, screen.board);     // three lines up
  screen.command(0x29);
  screen.frame();
  std::string rows;
  std::string scans;
  for (int line = 0; line < screen.chip.active_lines(); ++line) {
    rows += screen.line().front();
    scans += static_cast<char>('0' + screen.board.last.scan);
  }
  CHECK(rows == "ABBBBCCCSSSS    ");
  CHECK(scans == "3012301201230123");
}
