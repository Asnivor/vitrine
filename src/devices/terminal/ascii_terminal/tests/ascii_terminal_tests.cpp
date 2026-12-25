// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/terminal/ascii_terminal/ascii_terminal.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

using vitrine::devices::AsciiTerminal;
using Type = AsciiTerminal::Type;

namespace {

void send(AsciiTerminal& terminal, std::string_view text) {
  for (const char c : text) {
    terminal.receive(static_cast<std::uint8_t>(c));
  }
}

std::string line(const AsciiTerminal& terminal, int row) {
  std::string text;
  for (int column = 0; column < AsciiTerminal::kColumns; ++column) {
    text += terminal.character(row, column);
  }
  text.erase(text.find_last_not_of(' ') + 1);
  return text;
}

std::string typed(AsciiTerminal& terminal) {
  std::string text;
  while (const auto character = terminal.take()) {
    text += static_cast<char>(*character);
  }
  return text;
}

std::vector<std::uint32_t> picture(const AsciiTerminal& terminal, bool cursor) {
  std::vector<std::uint32_t> pixels(static_cast<std::size_t>(AsciiTerminal::kWidth) * AsciiTerminal::kHeight);
  terminal.draw(pixels.data(), AsciiTerminal::kWidth, {0, 1, 2}, cursor);
  return pixels;
}

} // namespace

TEST_CASE("Terminal: text, lines and scrolling", "[terminal]") {
  AsciiTerminal terminal(Type::kAdm3a);
  send(terminal, "ONE\r\nTWO");
  CHECK(line(terminal, 0) == "ONE");
  CHECK(line(terminal, 1) == "TWO");
  CHECK(terminal.row() == 1);
  CHECK(terminal.column() == 3);
  for (int i = 0; i < 23; ++i) {
    send(terminal, "\r\n");
  }
  CHECK(terminal.row() == 23);
  CHECK(line(terminal, 0) == "TWO");
}

TEST_CASE("Terminal: the end of a line", "[terminal]") {
  const std::string full(80, 'x');
  AsciiTerminal adm(Type::kAdm3a);
  send(adm, full + "y");
  CHECK(line(adm, 1) == "y");
  AsciiTerminal vt(Type::kVt52);
  send(vt, full + "y");
  CHECK(vt.row() == 0);
  CHECK(vt.character(0, 79) == 'y');
}

TEST_CASE("Terminal: the ADM-3A's codes", "[terminal]") {
  AsciiTerminal terminal(Type::kAdm3a);
  send(terminal, "\x1B=%*HERE");
  CHECK(terminal.row() == 5);
  CHECK(terminal.character(5, 10) == 'H');
  send(terminal, "\x08\x0B");
  CHECK(terminal.row() == 4);
  CHECK(terminal.column() == 13);
  send(terminal, "\x1E");
  CHECK((terminal.row() == 0 && terminal.column() == 0));
  send(terminal, "\x1B=~ "); // no such row
  CHECK(terminal.row() == 0);
  send(terminal, "\x1A");
  CHECK(line(terminal, 5).empty());
  CHECK_FALSE(terminal.take_bell());
  send(terminal, "\x07");
  CHECK(terminal.take_bell());
  CHECK_FALSE(terminal.take_bell());
}

TEST_CASE("Terminal: the TeleVideo's editing and dim characters", "[terminal]") {
  AsciiTerminal terminal(Type::kTelevideo);
  send(terminal, "ABCD\r\nEFGH\x1B= !\x1BT");
  CHECK(line(terminal, 0) == "A");
  send(terminal, "\x1B= \x20\x1B" "E");
  CHECK(line(terminal, 0).empty());
  CHECK(line(terminal, 2) == "EFGH");
  send(terminal, "\x1BR");
  CHECK(line(terminal, 1) == "EFGH");
  send(terminal, "\x1B=! \x1BW");
  CHECK(line(terminal, 1) == "FGH");
  send(terminal, "\x1BQ");
  CHECK(line(terminal, 1) == " FGH");
  send(terminal, "\x1B)d\x1B(b");
  CHECK(terminal.attributes(1, 0) == AsciiTerminal::kDim);
  CHECK(terminal.attributes(1, 1) == 0);
}

TEST_CASE("Terminal: the VT52's codes and answers", "[terminal]") {
  AsciiTerminal terminal(Type::kVt52);
  send(terminal, "\x1BY\"#MARK\x1B" "A\x1B" "B\x1B" "D");
  CHECK(line(terminal, 2) == "   MARK");
  CHECK(terminal.column() == 6);
  send(terminal, "\x1BK");
  CHECK(line(terminal, 2) == "   MAR");
  send(terminal, "\x1BH\x1BI"); // a line feed up at the top scrolls down
  CHECK(line(terminal, 3) == "   MAR");
  send(terminal, "\x1BJ");
  CHECK(line(terminal, 3).empty());
  send(terminal, "\x1BZ");
  CHECK(typed(terminal) == "\x1B/K");
  terminal.send_arrow(AsciiTerminal::Arrow::kLeft);
  CHECK(typed(terminal) == "\x1B" "D");
}

TEST_CASE("Terminal: the keyboard's queue keeps its order and drops what doesn't fit", "[terminal]") {
  AsciiTerminal terminal(Type::kAdm3a);
  for (int i = 0; i < 40; ++i) {
    terminal.send(static_cast<std::uint8_t>('0' + i));
  }
  const auto text = typed(terminal);
  CHECK(text.size() == 32);
  CHECK(text.front() == '0');
  CHECK(text.back() == '0' + 31);
  CHECK_FALSE(terminal.has_output());
}

TEST_CASE("Terminal: the picture", "[terminal]") {
  AsciiTerminal terminal(Type::kTelevideo);
  const auto lit = [](const std::vector<std::uint32_t>& pixels, std::uint32_t ink) {
    return std::count(pixels.begin(), pixels.end(), ink);
  };
  CHECK(lit(picture(terminal, false), 2) == 0);
  CHECK(lit(picture(terminal, true), 2) == AsciiTerminal::kCellWidth * AsciiTerminal::kCellHeight);
  // every character but the space has a shape of its own
  std::vector<std::vector<std::uint32_t>> shapes;
  for (char c = '!'; c <= '~'; ++c) {
    AsciiTerminal one(Type::kAdm3a);
    one.receive(static_cast<std::uint8_t>(c));
    shapes.push_back(picture(one, false));
    CHECK(lit(shapes.back(), 2) > 0);
  }
  std::sort(shapes.begin(), shapes.end());
  CHECK(std::adjacent_find(shapes.begin(), shapes.end()) == shapes.end());
  send(terminal, "\x1B)A");
  CHECK(lit(picture(terminal, false), 1) > 0);
}

TEST_CASE("Terminal: a savestate", "[terminal]") {
  AsciiTerminal terminal(Type::kVt52);
  send(terminal, "HELLO\x1BY%"); // halfway through a move of the cursor
  terminal.send('k');
  std::vector<std::byte> state;
  {
    auto writer = vitrine::emu::StateArchive::writer(state);
    terminal.sync_state(writer);
  }
  AsciiTerminal other(Type::kVt52);
  {
    auto reader = vitrine::emu::StateArchive::reader(state);
    other.sync_state(reader);
  }
  other.receive('*');
  CHECK(line(other, 0) == "HELLO");
  CHECK(other.row() == 5);
  CHECK(other.column() == 10);
  CHECK(typed(other) == "k");
}
