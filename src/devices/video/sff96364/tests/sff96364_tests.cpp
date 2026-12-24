// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/sff96364/sff96364.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <string>

namespace {

using vitrine::devices::Sff96364;

struct Terminal {
  std::array<std::uint8_t, Sff96364::kPage> text{};
  Sff96364 chip{text};

  Terminal() { chip.power_on(); }
  void write(const std::string& characters) {
    for (const char character : characters) {
      chip.strobe(Sff96364::kRight, true, static_cast<std::uint8_t>(character));
    }
  }
  void line(const std::string& characters) {
    write(characters);
    chip.strobe(Sff96364::kEraseToEnd, false, 0);
    chip.strobe(Sff96364::kLineFeed, false, 0);
  }
  char at(int row, int column) const { return static_cast<char>(text[chip.address(row, column)]); }
};

} // namespace

TEST_CASE("SF.F96364: characters go where the cursor is", "[sff96364]") {
  Terminal terminal;
  terminal.write("AB");
  CHECK(terminal.at(0, 0) == 'A');
  CHECK(terminal.at(0, 1) == 'B');
  CHECK(terminal.chip.column() == 2);
  terminal.chip.strobe(Sff96364::kLeft, false, 0);
  terminal.write("C");
  CHECK(terminal.at(0, 1) == 'C');
  terminal.write(std::string(62, '.'));
  CHECK(terminal.chip.row() == 1);
  CHECK(terminal.chip.column() == 0);
  terminal.chip.strobe(Sff96364::kUp, false, 0);
  terminal.chip.strobe(Sff96364::kEraseRow, false, 0);
  CHECK(terminal.at(0, 5) == ' ');
}

TEST_CASE("SF.F96364: the page scrolls by its start, and an erased page starts at the RAM's", "[sff96364]") {
  Terminal terminal;
  for (int line = 0; line < Sff96364::kRows; ++line) {
    terminal.line(std::string(1, static_cast<char>('a' + line)));
  }
  CHECK(terminal.at(0, 0) == 'b');
  CHECK(terminal.at(14, 0) == 'p');
  CHECK(terminal.at(15, 0) == ' ');
  CHECK(terminal.chip.address(0, 0) == Sff96364::kColumns);
  terminal.chip.strobe(Sff96364::kErasePage, false, 0);
  CHECK(terminal.chip.address(0, 0) == 0);
  CHECK(terminal.at(3, 0) == ' ');
}
