// SPDX-License-Identifier: BSD-3-Clause AND CC0-1.0 AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME src/mame/handheld/hh_tms1k.cpp (how the lights, buttons and loudspeakers are wired; BSD-3-Clause)
// and MAME src/mame/layout/comparca.lay and xl25.lay (where the lights and the print lie; CC0-1.0).
//
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Tables for Vitrine's own machine, with
// cases drawn anew.

// Games whose buttons light up: Computerized Arcade and XL 25.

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

} // namespace

std::vector<const TiGame*> lighted_games() {
  static const TiGame kComputerizedArcade = make_computerized_arcade();
  static const TiGame kXl25 = make_xl_25();
  return {&kComputerizedArcade, &kXl25};
}

} // namespace vitrine::cores::tms1000
