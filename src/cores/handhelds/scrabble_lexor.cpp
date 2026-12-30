// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/scrablex.cpp (how the buttons are wired; BSD-3-Clause)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Tables for Vitrine's own machine, with
// the display and the buttons laid out anew.

// Selchow & Righter's Scrabble Lexor, which was made with either of two chips. The keys stand as they are wired, in five rows
// of nine.

#include "cores/handhelds/scrabble_lexor.h"

#include "cores/handhelds/faces.h"
#include "cores/handhelds/shapes.h"

#include <array>
#include <cstddef>
#include <string>

namespace vitrine::cores::handhelds {
namespace {

constexpr Colour kCase{112, 30, 38};
constexpr Colour kTile{238, 222, 184};
constexpr Colour kGold{216, 176, 84};

struct Key {
  const char* control;
  const char* host;
  const char* label;
};
constexpr int kColumns = 9;
constexpr int kLetterRows = 3;
constexpr std::array<Key, 18> kOthers = {{
    // what the fourth line asks for, of which the first and the last place are empty
    {},
    {"Double", ",", "Double"},
    {"Triple", ".", "Triple"},
    {"Word", "/", "Word"},
    {"Bonus", "=", "Bonus"},
    {"Minus", "-", "-"},
    {"Clear", "Delete, Pad1 B", "Clear"},
    {"Enter", "Return, Pad1 A", "Enter"},
    {},
    // and the fifth
    {"Flash", "5, Pad1 X", "Flash"},
    {"Solo", "6, Pad1 Y", "Solo"},
    {"Score", "7, Pad1 RB", "Score"},
    {"1", "1, Pad1 Left", "1"},
    {"2", "2, Pad1 Up", "2"},
    {"3", "3, Pad1 Right", "3"},
    {"4", "4, Pad1 Down", "4"},
    {"Timer", "8, Pad1 LB", "Timer"},
    {"Review", "9, Pad1 Start", "Review"},
}};

constexpr double kLeft = 36;
constexpr double kTop = 236;
constexpr double kAcross = 72;
constexpr double kDown = 66;
constexpr double kWidth = 62;
constexpr double kHeight = 54;

// The functions and the players are above the letters, and what a word needs is below them.
[[nodiscard]] Button place(const Key& key_of, int line, int column, const Colour& cap, const Colour& ink) {
  const int row = line == 4 ? 0 : line + 1;
  return key(key_of.control, key_of.host, line, 1 << column, kLeft + kAcross * column, kTop + kDown * row, kWidth,
             kHeight, key_of.label, cap, ink);
}

void draw_case(Drawing& surface) {
  constexpr Print kPrints[] = {
      {Print::Shape::Box, 56, 72, 602, 122, kGold},
      {Print::Shape::Box, 60, 76, 594, 114, {24, 8, 10}},
  };
  draw_face(surface, {kCase, {"SCRABBLE LEXOR", {357, 42}, 24}, {}, kPrints});
}

} // namespace

Game scrabble_lexor(const char* id, const char* name) {
  constexpr int kPlaces = 8;
  Game game;
  game.id = id;
  game.name = name;
  game.maker = "Selchow & Righter";
  game.grids = kPlaces;
  game.share = kPlaces;
  game.width = 714;
  game.height = 590;
  game.behind = {58, 60, 64};
  game.draw = draw_case;
  for (int place_of = 0; place_of < kPlaces; ++place_of) {
    add_letter(game.lights, {place_of, 0, {105.0 + 72 * place_of, 133}, 68, kRedLight});
  }
  for (int number = 0; number < kColumns * kLetterRows; ++number) {
    const std::string letter = number < 26 ? std::string(1, static_cast<char>('A' + number)) : "Blank";
    const std::string host = number < 26 ? letter : "Space";
    game.buttons.push_back(place({letter.c_str(), host.c_str(), number < 26 ? letter.c_str() : "*"}, number / kColumns,
                                 number % kColumns, kTile, kBlack));
  }
  for (std::size_t number = 0; number < kOthers.size(); ++number) {
    if (kOthers[number].control != nullptr) {
      const int at = static_cast<int>(number);
      game.buttons.push_back(place(kOthers[number], kLetterRows + at / kColumns, at % kColumns, {58, 44, 42}, kWhite));
    }
  }
  return game;
}

} // namespace vitrine::cores::handhelds
