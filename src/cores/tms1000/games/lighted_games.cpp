// SPDX-License-Identifier: BSD-3-Clause AND CC0-1.0 AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/hh_tms1k.cpp (how the lights, buttons and loudspeakers are wired;
// BSD-3-Clause) and MAME @ db241df3f0 src/mame/layout/comparca.lay, xl25.lay and quizwizc.lay (where the lights and the
// print lie; CC0-1.0).
//
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Tables for Vitrine's own machine, with
// cases drawn anew.

// Games of rows of lamps: Computerized Arcade, XL 25 and the Quiz Wiz Challenger.

#include "cores/handhelds/shapes.h"
#include "cores/tms1000/games/games.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vitrine::cores::tms1000 {
namespace {

using namespace handhelds;
using Model = devices::Tms1000Model;

// ---- Computerized Arcade ----

// Nobody has read this chip's output array. MAME's author worked out from the lamps what the program puts out; the
// other words are not used.
constexpr std::array<std::uint16_t, 9> kArcadeOutputs = {0x00, 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80};

constexpr int kArcadeRows = 4;
constexpr double kPadWidth = 130;
constexpr double kPadHeight = 134;
[[nodiscard]] constexpr double pad_x(int pad) { return 50 + pad / kArcadeRows * 165.0; }
[[nodiscard]] constexpr double pad_y(int pad) { return 112 + pad % kArcadeRows * 178.0; }

struct Pad {
  const char* game;
  const char* host;
  Colour dark;
  Colour lit;
};
// Down each column in turn, as they are numbered.
constexpr std::array<Pad, 12> kPads = {{
    {"ORGAN", "1, Keypad 1, Pad1 Left", {76, 26, 138}, {168, 92, 255}},
    {"SONG WRITER", "2, Keypad 2, Pad1 Down", {146, 104, 30}, {255, 206, 96}},
    {"REPEAT", "3, Keypad 3, Pad1 Right", {146, 34, 114}, {255, 108, 222}},
    {"TORPEDO", "4, Keypad 4, Pad1 Up", {22, 98, 24}, {76, 232, 80}},
    {"TAG-IT", "5, Keypad 5, Pad1 X", {38, 42, 142}, {104, 112, 255}},
    {"ROULETTE", "6, Keypad 6, Pad1 A", {30, 126, 140}, {112, 244, 255}},
    {"BASEBALL", "7, Keypad 7, Pad1 B", {130, 128, 30}, {255, 252, 100}},
    {"REPEAT PLUS", "8, Keypad 8, Pad1 Y", {144, 62, 28}, {255, 142, 78}},
    {"TREASURE HUNT", "9, Keypad 9, Pad1 LB", {76, 140, 70}, {172, 255, 164}},
    {"COMPETE", "0, Keypad 0, Pad1 RB", {146, 34, 36}, {255, 96, 98}},
    {"FIRE AWAY", "-, Keypad Minus, Pad1 LT", {98, 72, 144}, {204, 166, 255}},
    {"HIDE 'N SEEK", "=, Keypad Plus, Pad1 RT", {92, 38, 16}, {214, 108, 60}},
}};

void draw_computerized_arcade(Drawing& surface) {
  surface.box(6, 4, 528, 872, 18, kBlack);
  surface.box(10, 8, 520, 864, 16, {206, 206, 208});
  surface.box(10, 74, 520, 740, 0, {30, 30, 34});
  surface.text("COMPUTERIZED ARCADE", {270, 26}, 15, {40, 40, 46});
  for (int pad = 0; pad < static_cast<int>(kPads.size()); ++pad) {
    const Pad& it = kPads[static_cast<std::size_t>(pad)];
    surface.box(pad_x(pad), pad_y(pad), kPadWidth, kPadHeight, 6, it.dark);
    surface.text(it.game, {pad_x(pad) + 58, pad_y(pad) + kPadHeight + 15}, 10, kWhite);
    surface.text(std::to_string(pad + 1), {pad_x(pad) + 136, pad_y(pad) + kPadHeight + 15}, 13, kWhite);
  }
}

// The lamps of the buttons 1 to 8 hang on the O outputs and those of 9 to 12 on R0 to R3.
Game::Outputs wire_computerized_arcade(std::uint32_t r, std::uint32_t o) {
  return {1, (o & 0xFF) | ((r & 0x0F) << 8), (r >> 5) & 0x1F, binary_speaker(r & 0x400)};
}

TiGame make_computerized_arcade() {
  TiGame made;
  Game& game = made.game;
  game.id = "comparc";
  game.name = "Computerized Arcade";
  game.maker = "Tandy";
  game.clock_hz = 375'000;
  game.cycles = kPeriods;
  game.grids = 1;
  game.share = 2;
  game.width = 540;
  game.height = 880;
  game.behind = {58, 60, 64};
  game.draw = draw_computerized_arcade;
  constexpr std::array<int, 3> kLines = {3, 4, 0}; // of the buttons 1 to 4, 5 to 8 and 9 to 12
  for (int pad = 0; pad < static_cast<int>(kPads.size()); ++pad) {
    const Pad& it = kPads[static_cast<std::size_t>(pad)];
    game.lights.push_back(bar(0, pad, pad_x(pad) + 4, pad_y(pad) + 4, kPadWidth - 8, kPadHeight - 8, it.lit));
    game.buttons.push_back(bare("Lighted Button " + std::to_string(pad + 1), it.host,
                                kLines[static_cast<std::size_t>(pad / kArcadeRows)], 8 >> pad % kArcadeRows, pad_x(pad),
                                pad_y(pad), kPadWidth, kPadHeight));
  }
  const Colour orange{230, 166, 76};
  const Colour grey{70, 70, 74};
  game.buttons.push_back(key("Repeat 2", "R", 2, 1, 112, 42, 126, 28, "Repeat-2", orange));
  game.buttons.push_back(key("Space 2", "T", 1, 1, 302, 42, 126, 28, "Space-2", orange));
  game.buttons.push_back(key("Start", "Return, Pad1 Start", 1, 8, 46, 822, 126, 40, "Start", grey, kWhite));
  game.buttons.push_back(key("Game Selector", "S, Pad1 Back", 1, 4, 207, 822, 126, 40, "Select", grey, kWhite));
  game.buttons.push_back(
      key("Play 2 or Hit 7", "P, Pad1 LStick", 1, 2, 368, 822, 126, 40, "Play-2/Hit-7", grey, kWhite));
  made.chip = Model::Tms1100;
  made.program = {"cd7282sl", 2048, "42ebd3de3449f371b99937f9df39c240d15ac686"};
  made.known_outputs = kArcadeOutputs;
  made.wire = wire_computerized_arcade;
  return made;
}

// ---- XL 25 ----

constexpr int kSide = 5; // squares
constexpr double kSquare = 72;
[[nodiscard]] constexpr double square_at(int index) { return 40 + index * 92.0; }
constexpr double kFunctionRow = 536;

constexpr std::array<std::array<const char*, 3>, kSide> kFunctions = {
    {{"STORE", "RECALL", ""}, {"CROSS", "KNIGHT", "SCORE"}, {"CLEAR", "", ""}, {"RANDOM", "", ""}, {"SOUND", "", ""}}};

void draw_xl_25(Drawing& surface) {
  surface.box(6, 4, 508, 692, 24, kBlack);
  surface.shaded_box(10, 8, 500, 684, 22, {52, 52, 58}, {30, 30, 34});
  surface.box(26, 26, 468, 468, 10, {18, 18, 20});
  const Colour button{58, 14, 16};
  for (int row = 0; row < kSide; ++row) {
    for (int column = 0; column < kSide; ++column) {
      surface.box(square_at(column), square_at(row), kSquare, kSquare, 8, button);
    }
  }
  for (int column = 0; column < kSide; ++column) {
    surface.box(square_at(column), kFunctionRow, kSquare, kSquare, 8, button);
    double y = kFunctionRow + kSquare + 14;
    for (const char* line : kFunctions[static_cast<std::size_t>(column)]) {
      surface.text(line, {square_at(column) + kSquare / 2, y}, 10, kWhite);
      y += 16;
    }
  }
  surface.text("XL 25", {260, 516}, 18, {226, 60, 50}, 0.17);
}

// O6 is the loudspeaker. O5 keeps the chip awake.
Game::Outputs wire_xl_25(std::uint32_t r, std::uint32_t o) {
  return {r & 0x3FF, (o >> 1) & 7, r & 0x3FF, binary_speaker(o & 0x40)};
}

TiGame make_xl_25() {
  TiGame made;
  Game& game = made.game;
  game.id = "xl25";
  game.name = "XL 25";
  game.maker = "Vulcan Electronics";
  game.clock_hz = 300'000;
  game.cycles = kPeriods;
  game.grids = 10;
  game.share = 12;
  game.width = 520;
  game.height = 700;
  game.behind = {58, 60, 64};
  game.draw = draw_xl_25;
  constexpr double kLamp = 28;
  constexpr double kMiddle = kSquare / 2;
  constexpr std::array<const char*, 25> kKeys = {"1", "2", "3", "4", "5", "Q", "W", "E", "R", "T", "A", "S", "D",
                                                 "F", "G", "Z", "X", "C", "V", "B", "Y", "U", "I", "O", "P"};
  constexpr int kUpperRows = 3; // on R0 to R4; the others are on R5 to R9
  for (int row = 0; row < kSide; ++row) {
    for (int column = 0; column < kSide; ++column) {
      const int number = row * kSide + column;
      const int line = row < kUpperRows ? column : column + kSide;
      const int bit = row < kUpperRows ? row : row - kUpperRows;
      game.lights.push_back(disc(line, bit, square_at(column) + kMiddle, square_at(row) + kMiddle, kLamp));
      game.buttons.push_back(bare("Square " + std::to_string(number + 1), kKeys[static_cast<std::size_t>(number)], line,
                                  1 << bit, square_at(column), square_at(row), kSquare, kSquare));
    }
  }
  struct Function {
    const char* control;
    const char* host;
    bool lamp;
  };
  constexpr std::array<Function, kSide> kButtons = {{{"Store or Recall", "6, Pad1 X", false},
                                                     {"Cross or Knight or Score", "7, Pad1 Y", true},
                                                     {"Clear Lights", "8, Delete, Pad1 Back", false},
                                                     {"Random Lights", "9, Return, Pad1 Start", true},
                                                     {"Sound", "0, Pad1 B", true}}};
  int column = 0;
  for (const Function& button : kButtons) {
    constexpr int kBit = 2;
    const double x = square_at(column);
    if (button.lamp) {
      game.lights.push_back(disc(column + kSide, kBit, x + kMiddle, kFunctionRow + kMiddle, kLamp));
    }
    game.buttons.push_back(
        bare(button.control, button.host, column + kSide, 1 << kBit, x, kFunctionRow, kSquare, kSquare));
    ++column;
  }
  made.chip = Model::Tms1000C;
  made.program = {"mp4486a", 1024, "377fcc68a517260acd51eb9746cd62914a75d739"};
  made.output_array = {"tms1000c_xl25_output.pla", 558, "e0fa1b9388948197b4de2edd3cd02fbde1dbabbb"};
  made.extra = Extra::Sleep;
  made.wire = wire_xl_25;
  return made;
}

// ---- Quiz Wiz Challenger ----

// The lamps stand in a cross, a row for each player: 1 is at the bottom and the others follow counterclockwise. A lamp
// in the middle is always lit.
constexpr double kCrossMiddle = 360;
constexpr double kFirstLamp = 100; // from the middle
constexpr double kLampPitch = 40;
constexpr double kAnswerSize = 46;

struct Side {
  int line;  // of its lamps and of its buttons
  Point out; // the way from the middle to the player
};
constexpr std::array<Side, 4> kSides = {{{0, {0, 1}}, {3, {1, 0}}, {2, {0, -1}}, {1, {-1, 0}}}};
constexpr std::array<std::array<const char*, 4>, 4> kAnswerKeys = {
    {{"Z, Pad1 A", "X, Pad1 B", "C, Pad1 X", "V, Pad1 Y"},
     {"Keypad 1, Pad2 A", "Keypad 2, Pad2 B", "Keypad 3, Pad2 X", "Keypad 4, Pad2 Y"},
     {"U, Pad3 A", "I, Pad3 B", "O, Pad3 X", "P, Pad3 Y"},
     {"A, Pad4 A", "S, Pad4 B", "D, Pad4 X", "F, Pad4 Y"}}};

[[nodiscard]] constexpr Point lamp_at(const Side& side, int number) {
  const double distance = kFirstLamp + number * kLampPitch;
  return {kCrossMiddle + side.out.x * distance, kCrossMiddle + side.out.y * distance};
}

void draw_quiz_wiz_challenger(Drawing& surface) {
  surface.box(6, 4, 708, 852, 30, kBlack);
  surface.shaded_box(10, 8, 700, 844, 28, {42, 62, 130}, {26, 40, 92});
  surface.box(30, 30, 660, 660, 20, {16, 18, 26});
  for (const Side& side : kSides) {
    for (int number = 0; number < 4; ++number) {
      const Point at = lamp_at(side, number);
      const Point beside{at.x + (side.out.y != 0 ? 24 : 0), at.y + (side.out.x != 0 ? 24 : 0)};
      surface.text(std::to_string(4 - number), beside, 12, kWhite);
    }
  }
  surface.box(kCrossMiddle - 58, kCrossMiddle - 58, 116, 116, 58, kWhite);
  surface.box(kCrossMiddle - 52, kCrossMiddle - 52, 104, 104, 52, kBlack);
  surface.box(60, 726, 160, 80, 8, kBlack);
  surface.text("QUIZ WIZ", {140, 822}, 18, {230, 220, 110}, 0.17);
  surface.text("CHALLENGER", {140, 842}, 11, kWhite);
}

// What the eight cartridges that are known join to the input K1. There is nothing else in one: the questions are in its
// book. Each has a line of its own here, after the program's.
constexpr int kFirstCartridge = 8;
constexpr std::array<std::uint32_t, 6> kCartridges = {0x0D0, 0x230, 0x2C0, 0x2D0, 0x2E0, 0x170};

// O0 to O6 are the segments g to a, in this order, and those of the lamps too. O7 always lights the lamp in the middle.
Game::Outputs wire_quiz_wiz_challenger(std::uint32_t r, std::uint32_t o) {
  std::uint32_t segments = o & 0x80;
  for (int bit = 0; bit < 7; ++bit) {
    segments |= ((o >> bit) & 1) << (6 - bit);
  }
  std::uint32_t asked = r & 0x3F;
  for (std::size_t index = 0; index < kCartridges.size(); ++index) {
    asked |= (r & kCartridges[index]) != 0 ? 1u << (static_cast<std::size_t>(kFirstCartridge) + index) : 0u;
  }
  constexpr std::uint32_t kAlwaysOn = 0x400;
  return {(r & 0x3FF) | kAlwaysOn, segments, asked, binary_speaker(r & 0x400)};
}

TiGame make_quiz_wiz_challenger() {
  TiGame made;
  Game& game = made.game;
  game.id = "quizwizc";
  game.name = "Quiz Wiz Challenger";
  game.maker = "Coleco";
  game.clock_hz = 300'000;
  game.cycles = kPeriods;
  game.grids = 11;
  game.share = 12;
  game.width = 720;
  game.height = 860;
  game.behind = {58, 60, 64};
  game.draw = draw_quiz_wiz_challenger;
  game.lights.push_back(disc(10, 7, kCrossMiddle, kCrossMiddle, 24));
  for (int digit = 0; digit < 4; ++digit) {
    add_digit(game.lights, {6 + digit, 0, {85 + digit * 36.0, 766}, 50, kRedLight, false});
  }
  constexpr std::array<const char*, 4> kLetters = {"A", "B", "C", "D"};
  for (std::size_t player = 0; player < kSides.size(); ++player) {
    const Side& side = kSides[player];
    for (int number = 0; number < 4; ++number) {
      const Point at = lamp_at(side, number);
      game.lights.push_back(disc(side.line, number, at.x, at.y, 22));
      // the buttons lie along the edge, A at the player's left
      const double along = (number - 1.5) * (kAnswerSize + 8);
      const double edge = 300;
      const Point key_at{kCrossMiddle + side.out.x * edge + side.out.y * along,
                         kCrossMiddle + side.out.y * edge - side.out.x * along};
      game.buttons.push_back(
          key("Player " + std::to_string(player + 1) + " " + kLetters[static_cast<std::size_t>(number)],
              kAnswerKeys[player][static_cast<std::size_t>(number)], side.line, 1 << number, key_at.x - kAnswerSize / 2,
              key_at.y - kAnswerSize / 2, kAnswerSize, kAnswerSize, kLetters[static_cast<std::size_t>(number)],
              {214, 60, 48}, kWhite));
    }
  }
  game.buttons.push_back(
      key("Go", "Return, Pad1 Start, Keypad Enter", 4, 2, 250, 722, 90, 44, "GO", {60, 150, 72}, kWhite));
  game.buttons.push_back(key("Slow Forward", "Up, Pad1 Up", 4, 8, 350, 722, 90, 44, ">", {224, 190, 60}));
  game.buttons.push_back(key("Fast Forward", "Right, Pad1 Right", 4, 4, 450, 722, 90, 44, ">>", {224, 190, 60}));
  game.switches.push_back(slide("Game Switch", "1, Pad1 Back", "Game", {{"1", 5, 0}, {"2", 5, 2}}, 580, 744, 80, 16));
  constexpr int kLine = kFirstCartridge;
  game.switches.push_back(slide("Quiz Cartridge", "4, Pad1 LB", "Cartridge",
                                {{"1", kLine, 1},      // 1001 Questions, General Knowledge
                                 {"2", kLine + 1, 1},  // The World of Sports
                                 {"3", kLine + 2, 1},  // Movies and TV
                                 {"4", kLine + 3, 1},  // People and Places, Super Heroes (10)
                                 {"5", kLine + 4, 1},  // Trivia
                                 {"6", kLine + 5, 1}}, // Music and Books
                                250, 806, 290, 16));
  made.chip = Model::Tms1000;
  made.program = {"m32001", 1024, "38c84f7416f79aa679f434a3d35df54cd9aa528a"};
  made.output_array = {"tms1000_quizwizc_output.pla", 365, "8f61bf736eb41d7029a6b165cc0a184ba0a70a2a"};
  made.wire = wire_quiz_wiz_challenger;
  return made;
}

} // namespace

std::vector<const TiGame*> lighted_games() {
  static const TiGame kComputerizedArcade = make_computerized_arcade();
  static const TiGame kXl25 = make_xl_25();
  static const TiGame kQuizWizChallenger = make_quiz_wiz_challenger();
  return {&kComputerizedArcade, &kXl25, &kQuizWizChallenger};
}

} // namespace vitrine::cores::tms1000
