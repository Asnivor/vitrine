// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/vtech/gm.cpp (how the digits and keys are wired)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Tables for Vitrine's own machine; the
// pictures of the cases are ours.

#include "cores/gamemachine/games.h"

#include "cores/handhelds/shapes.h"

#include <array>
#include <string>

namespace vitrine::cores::gamemachine {
namespace {

using namespace handhelds;

constexpr Colour kGreenDigit{70, 245, 205}; // vacuum fluorescent
constexpr Colour kPlastic{58, 44, 42};
constexpr Colour kPanel{226, 224, 206};

Game base(const char* id, const char* name, int clock_hz, int width, int height, void (*draw)(Drawing&)) {
  Game game;
  game.id = id;
  game.name = name;
  game.clock_hz = clock_hz;
  game.cycles = 4;
  game.grids = kDigits + kLamps;
  game.share = kDigits + 2;
  game.width = width;
  game.height = height;
  game.draw = draw;
  return game;
}

// ---- the table-top one: two rows of ten keys under a wide window ----

constexpr double kKeyPitch = 82;
[[nodiscard]] constexpr double key_x(int column) { return 92 + column * kKeyPitch; }
constexpr double kUpperKeys = 420;
constexpr double kLowerKeys = 506;
constexpr double kKeySize = 40;

void draw_table_top(Drawing& surface) {
  surface.box(6, 6, 908, 588, 26, kBlack);
  surface.shaded_box(12, 10, 896, 576, 22, boards::mix(kPlastic, kWhite, 0.14), kPlastic);
  for (int row = 0; row < 9; ++row) {
    for (int column = 0; column < 7; ++column) {
      surface.box(52 + column * 24, 70 + row * 17, 17, 6, 2, kBlack);
    }
  }
  surface.box(48, 262, 172, 34, 3, kPanel);
  surface.text("GAME MACHINE", {134, 279}, 13, kBlack);
  surface.box(248, 34, 632, 290, 16, {168, 166, 160});
  surface.box(254, 40, 620, 278, 12, {8, 10, 10});
  surface.text("THE GAME MACHINE", {430, 82}, 20, kWhite);
  surface.box(44, 356, 836, 200, 8, kPanel);
  constexpr std::array<const char*, 10> kUpper = {"RETURN", "MS", "MR", "+/-", ".", "+=", "-=", "X", "/", "CL"};
  constexpr std::array<const char*, 10> kLower = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9"};
  constexpr std::array<const char*, 10> kRace = {"BRAKE", "GAS", "", "", "", "", "", "DOWN", "DOWN", "DOWN"};
  for (int column = 0; column < 10; ++column) {
    const auto index = static_cast<std::size_t>(column);
    surface.text(kUpper[index], {key_x(column), kUpperKeys - 32}, 12, kBlack);
    surface.text(kLower[index], {key_x(column), kLowerKeys - 32}, 14, kBlack);
    surface.text(kRace[index], {key_x(column), kLowerKeys + 34}, 9, {70, 84, 40});
  }
  for (int column = 7; column < 10; ++column) {
    surface.text("UP", {key_x(column), kUpperKeys + 31}, 9, {70, 84, 40});
  }
}

Machine make_table_top() {
  Machine made;
  made.game = base("gamemach", "The Game Machine", 2'100'000, 920, 600, draw_table_top);
  Game& game = made.game;
  game.maker = "Waddingtons and others";
  for (int digit = 0; digit < kDigits; ++digit) {
    add_digit(game.lights, {digit, 0, {826.0 - digit * 47, 210}, 60, kGreenDigit, true});
  }
  struct Key {
    const char* control;
    const char* host;
  };
  // Grand Prix is steered with the three keys at the right of either row, braked with 0 and sped up with 1.
  constexpr std::array<Key, 10> kUpper = {{{"Return", "Return, Pad1 Back"},
                                           {"MS", "Q, Pad1 X"},
                                           {"MR", "W, Pad1 Y"},
                                           {"Sign", "E, Pad1 Start"},
                                           {"Point", "., Keypad ."},
                                           {"Plus", "T, Keypad +, Pad1 LB"},
                                           {"Minus", "Y, Keypad -, Pad1 RB"},
                                           {"Times", "U, Keypad *"},
                                           {"Divide", "I, Keypad /, Up, Pad1 Up, Pad1 LStickUp"},
                                           {"Clear", "O"}}};
  constexpr std::array<Key, 10> kLower = {{{"0", "0, Keypad 0, Pad1 B"},
                                           {"1", "1, Keypad 1, Pad1 A"},
                                           {"2", "2, Keypad 2"},
                                           {"3", "3, Keypad 3"},
                                           {"4", "4, Keypad 4"},
                                           {"5", "5, Keypad 5"},
                                           {"6", "6, Keypad 6"},
                                           {"7", "7, Keypad 7, Down, Pad1 Down, Pad1 LStickDown"},
                                           {"8", "8, Keypad 8"},
                                           {"9", "9, Keypad 9"}}};
  const auto add = [&game](const Key& key, int column, int bits, double y, const Colour& cap) {
    game.buttons.push_back(round_key(key.control, key.host, 10 - column, bits, key_x(column) - kKeySize / 2,
                                     y - kKeySize / 2, kKeySize, "", cap, kBlack));
  };
  for (int column = 0; column < 10; ++column) {
    const auto index = static_cast<std::size_t>(column);
    add(kUpper[index], column, kFirstKeys, kUpperKeys, column == 0 ? Colour{232, 184, 40} : kWhite);
    add(kLower[index], column, kSecondKeys, kLowerKeys, {40, 38, 40});
  }
  made.label = "MK14154N 2001";
  made.sha1 = "73d84e59952b751c76dff8bf259b98e1f9136b41";
  made.table_top = true;
  return made;
}

// ---- the hand-held one: 24 keys, digits and a lamp for each game. How its keys lie is a guess. ----

constexpr std::array<const char*, 4> kGames = {"SPEEDWAY", "BRAIN DRAIN", "BLACK JACK", "CALCULATOR"};
[[nodiscard]] constexpr double small_x(int column) { return 34 + column * 112; }
[[nodiscard]] constexpr double small_y(int row) { return 260 + row * 82; }

void draw_handheld(Drawing& surface) {
  surface.box(6, 4, 468, 762, 30, kBlack);
  surface.shaded_box(10, 4, 460, 754, 28, {70, 70, 76}, {38, 38, 44});
  surface.box(24, 24, 432, 176, 10, {30, 6, 8});
  surface.text("4 IN 1 ELECTRONIC GAMES", {240, 184}, 12, kWhite);
  for (std::size_t index = 0; index < kGames.size(); ++index) {
    surface.text(kGames[index], {small_x(static_cast<int>(index)) + 48, 74}, 10, kWhite);
    surface.text(kGames[index], {small_x(static_cast<int>(index)) + 48, small_y(0) - 14}, 9, kWhite);
  }
}

Machine make_handheld() {
  Machine made;
  made.game = base("v4in1eg", "4 in 1 Electronic Games", 2'200'000, 480, 770, draw_handheld);
  Game& game = made.game;
  game.maker = "VTech";
  for (int digit = 0; digit < kDigits; ++digit) {
    add_digit(game.lights, {digit, 0, {427.0 - digit * 34, 126}, 44, kRedLight, true});
  }
  for (int lamp = 0; lamp < kLamps; ++lamp) {
    game.lights.push_back(disc(kDigits + lamp, kLampSegment, small_x(lamp) + 48, 50, 16));
  }
  struct Key {
    const char* control;
    const char* label;
    const char* host;
    int line;
    int bits;
  };
  constexpr const char* kUp = "Up, I, Keypad /, Pad1 Up, Pad1 LStickUp";
  constexpr const char* kDown = "Down, U, Keypad *, Pad1 Down, Pad1 LStickDown";
  constexpr std::array<std::array<Key, 4>, 6> kKeys = {{
      {{{"Speedway", "1", "F1, Z, Pad1 LB", 7, kFirstKeys},
        {"Brain Drain", "2", "X", 5, kFirstKeys},
        {"Black Jack", "3", "C, Pad1 RB", 4, kFirstKeys},
        {"Calculator", "4 C", "V", 6, kFirstKeys}}},
      {{{"Code", "CODE M+", "Q", 0, kFirstKeys},
        {"Manual", "MAN M-", "W", 1, kFirstKeys},
        {"Exam", "EXAM MR", "E", 2, kFirstKeys},
        {"Enter", "ENTER MC", "R", 3, kFirstKeys}}},
      {{{"7 Gas", "7 GAS", "7, Keypad 7, Space, Pad1 A", 4, kSecondKeys},
        {"8", "8", "8, Keypad 8", 3, kSecondKeys},
        {"9", "9", "9, Keypad 9", 2, kSecondKeys},
        {"Up", "UP /", kUp, 9, kFirstKeys}}},
      {{{"4 Brake", "4 BRAKE", "4, Keypad 4, B, Pad1 B", 7, kSecondKeys},
        {"5", "5", "5, Keypad 5", 6, kSecondKeys},
        {"6", "6", "6, Keypad 6", 5, kSecondKeys},
        {"Down", "DOWN X", kDown, 10, kFirstKeys}}},
      {{{"1 Hit", "1 HIT", "1, Keypad 1, Pad1 X", 10, kSecondKeys},
        {"2 Double", "2 DBL", "2, Keypad 2", 9, kSecondKeys},
        {"3 Split", "3 SPLIT", "3, Keypad 3", 8, kSecondKeys},
        {"Insurance", "INSUR -", "Y, Keypad -", 11, kFirstKeys}}},
      {{{"0 Stand", "0 STAND", "0, Keypad 0, Pad1 Y", 11, kSecondKeys},
        {"Bet", ". BET", "., Keypad .", 1, kSecondKeys},
        {"Total", "= TOTAL", "Return, Keypad Enter, Pad1 Start", 8, kFirstKeys},
        {"Plus", "CLEAR +", "T, Keypad +, Pad1 Back", 0, kSecondKeys}}},
  }};
  for (int row = 0; row < 6; ++row) {
    for (int column = 0; column < 4; ++column) {
      const Key& item = kKeys[static_cast<std::size_t>(row)][static_cast<std::size_t>(column)];
      const bool chooses = row == 0;
      game.buttons.push_back(key(item.control, item.host, item.line, item.bits, small_x(column), small_y(row), 96, 58,
                                 item.label, chooses ? Colour{206, 60, 44} : kPanel, chooses ? kWhite : kBlack));
    }
  }
  made.label = "MK14336N 2011";
  made.sha1 = "8bceff44d80a5d3c1ef6f80a79d03f4083edc280";
  return made;
}

} // namespace

std::span<const Machine* const> machines() {
  static const Machine kTableTop = make_table_top();
  static const Machine kHandheld = make_handheld();
  static const std::array<const Machine*, 2> kAll = {&kTableTop, &kHandheld};
  return kAll;
}

} // namespace vitrine::cores::gamemachine
