// SPDX-License-Identifier: BSD-3-Clause AND CC0-1.0 AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/hh_cop400.cpp (how the lights, buttons and loudspeakers are wired;
// BSD-3-Clause) and MAME @ db241df3f0 src/mame/layout/{mdallas, scat}.lay (where the lights and the print lie; CC0-1.0)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Tables for Vitrine's own machine, with
// the buttons laid out anew.

// The banker of a board game, a programmer's aid and two calculators.

#include "cores/cop400/games.h"
#include "cores/handhelds/faces.h"
#include "cores/handhelds/shapes.h"

#include <cstdint>
#include <vector>

namespace vitrine::cores::cop400 {
namespace {

using namespace handhelds;
using Outputs = Game::Outputs;
using P = Print::Shape;
using L = Lamp::Shape;

// The digits' bars lie on L the other way round.
[[nodiscard]] std::uint32_t mirrored(std::uint8_t lines) {
  std::uint32_t bars = 0;
  for (int line = 0; line < 8; ++line) {
    bars |= ((static_cast<std::uint32_t>(lines) >> line) & 1u) << (7 - line);
  }
  return bars;
}

// ---- Dalla$ ----

constexpr Print kDallasPrints[] = {
    {P::Box, -4, -3, 88, 21, {30, 6, 8}},
};
constexpr Lamp kDallasLamps[] = {
    {7, 0, L::DigitAndPoint, 0, 0, 10, 15},  {6, 0, L::DigitAndPoint, 10, 0, 10, 15},
    {5, 0, L::DigitAndPoint, 20, 0, 10, 15}, {4, 0, L::DigitAndPoint, 30, 0, 10, 15},
    {3, 0, L::DigitAndPoint, 40, 0, 10, 15}, {2, 0, L::DigitAndPoint, 50, 0, 10, 15},
    {1, 0, L::DigitAndPoint, 60, 0, 10, 15}, {0, 0, L::DigitAndPoint, 70, 0, 10, 15},
};
constexpr Scale kDallasScale{5, 60, 44};

Outputs wire_dallas(const Pins& pins) {
  return {~((static_cast<std::uint32_t>(pins.d) << 4) | pins.g) & 0xFF, pins.l, low_lines(pins.g | (pins.d << 4), 0, 6),
          loud(pins.so)};
}
Inputs read_dallas(const Pins& pins, const Lines& lines) {
  Inputs in;
  in.in = static_cast<std::uint8_t>(~down(lines, pins.g | (pins.d << 4), 0, 6) & 0x0F);
  return in;
}

CopGame make_dallas() {
  CopGame made;
  Game& game = made.game;
  game.id = "mdallas";
  game.name = "Dalla$";
  game.maker = "Mattel Electronics";
  game.clock_hz = 900'000;
  game.cycles = 16;
  game.grids = 8;
  game.share = 8;
  game.width = 520;
  game.height = 700;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{40, 92, 62}, {"DALLA$", {260, 160}, 18}, kDallasScale, kDallasPrints});
  };
  add_lamps(game.lights, kDallasLamps, kDallasScale);
  game.buttons = {
      key("Yes", "Y, Pad1 B", 5, 2, 152, 190, 100, 66, "Yes", {60, 150, 72}, kWhite),
      key("No", "N, Pad1 LStickLeft", 5, 1, 264, 190, 100, 66, "No", {198, 44, 38}, kWhite),
      key("Next", "X, Pad1 RStick", 4, 4, 376, 190, 100, 66, "Next", {226, 190, 52}),
      key("West", "Left", 4, 1, 40, 272, 100, 66, "< W", {52, 98, 186}, kWhite),
      key("North", "Up", 5, 8, 152, 272, 100, 66, "^ N", {52, 98, 186}, kWhite),
      key("South", "Down", 5, 4, 264, 272, 100, 66, "V S", {52, 98, 186}, kWhite),
      key("East", "Right", 4, 8, 376, 272, 100, 66, "E >", {52, 98, 186}, kWhite),
      key("Key 7", "7, Keypad 7, Pad1 LB", 3, 1, 40, 354, 100, 66, "7"),
      key("Key 8", "8, Keypad 8, Pad1 Up", 3, 2, 152, 354, 100, 66, "8"),
      key("Key 9", "9, Keypad 9, Pad1 RB", 3, 4, 264, 354, 100, 66, "9"),
      key("Status", "T, Pad1 LStick", 3, 8, 376, 354, 100, 66, "Status", {226, 190, 52}),
      key("Key 4", "4, Keypad 4, Pad1 Left", 2, 1, 40, 436, 100, 66, "4"),
      key("Key 5", "5, Keypad 5, Pad1 A", 2, 2, 152, 436, 100, 66, "5"),
      key("Key 6", "6, Keypad 6, Pad1 Right", 2, 4, 264, 436, 100, 66, "6"),
      key("Assets", "A", 2, 8, 376, 436, 100, 66, "Assets", {226, 190, 52}),
      key("Key 1", "1, Keypad 1, Pad1 LT", 1, 1, 40, 518, 100, 66, "1"),
      key("Key 2", "2, Keypad 2, Pad1 Down", 1, 2, 152, 518, 100, 66, "2"),
      key("Key 3", "3, Keypad 3, Pad1 RT", 1, 4, 264, 518, 100, 66, "3"),
      key("Start Game", "S, Pad1 Back", 1, 8, 376, 518, 100, 66, "Start", {226, 190, 52}),
      key("Clear", "Delete, Backspace, Pad1 X", 0, 1, 40, 600, 100, 66, "Clear", {198, 44, 38}, kWhite),
      key("Key 0", "0, Keypad 0, Pad1 Y", 0, 2, 152, 600, 100, 66, "0"),
      key("Move", "M", 0, 4, 264, 600, 100, 66, "Move", {226, 190, 52}),
      key("Enter", "Return, Keypad Enter, Pad1 Start", 0, 8, 376, 600, 100, 66, "Enter", {60, 150, 72}, kWhite),
  };
  made.chip = devices::Cop400Model::Cop444;
  made.program = {"cop444l-hyn_n", "778d24512180892f58c49df3c72ca77b2618d63b"};
  made.wire = wire_dallas;
  made.read = read_dallas;
  return made;
}

// ---- COPS Pocket Assistant ----

constexpr Scale kPocketAssistantScale{5, 60, 44};

Outputs wire_pocket_assistant(const Pins& pins) {
  return {~((static_cast<std::uint32_t>(pins.d) << 4) | pins.g) & 0xFF, pins.l, low_lines(pins.g | (pins.d << 4), 0, 6),
          loud(pins.so)};
}
Inputs read_pocket_assistant(const Pins& pins, const Lines& lines) {
  Inputs in;
  in.in = static_cast<std::uint8_t>(~down(lines, pins.g | (pins.d << 4), 0, 6) & 0x0F);
  return in;
}

CopGame make_pocket_assistant() {
  CopGame made;
  Game& game = made.game;
  game.id = "copspa";
  game.name = "COPS Pocket Assistant";
  game.maker = "National Semiconductor";
  game.clock_hz = 900'000;
  game.cycles = 16;
  game.grids = 8;
  game.share = 8;
  game.width = 520;
  game.height = 700;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{60, 74, 66}, {"COPS POCKET ASSISTANT", {260, 160}, 18}, kPocketAssistantScale, kDallasPrints});
  };
  add_lamps(game.lights, kDallasLamps, kPocketAssistantScale);
  game.buttons = {
      key("Reset Key", "T, Pad1 Back", 5, 2, 152, 190, 100, 66, "Reset\nX", {198, 44, 38}, kWhite),
      key("Exec", "X, Pad1 Start", 5, 1, 264, 190, 100, 66, "Exec\nLD", {60, 150, 72}, kWhite),
      key("Modify", "M, Pad1 X", 5, 4, 376, 190, 100, 66, "Modify\nXIS", {52, 98, 186}, kWhite),
      key("Prog", "P, Pad1 LStick", 4, 1, 40, 272, 100, 66, "Prog", {52, 98, 186}, kWhite),
      key("Disp", "I, Pad1 RStick", 5, 8, 152, 272, 100, 66, "Disp\nXDS", {52, 98, 186}, kWhite),
      key("Single Step", "S", 4, 4, 264, 272, 100, 66, "SS\nAISC", {52, 98, 186}, kWhite),
      key("Run", "R, Pad1 B", 4, 8, 376, 272, 100, 66, "Run\nSTII", {60, 150, 72}, kWhite),
      key("Key C", "C", 3, 1, 40, 354, 100, 66, "C\nLBI", {226, 190, 52}),
      key("Key D", "D", 3, 2, 152, 354, 100, 66, "D\nSMB", {226, 190, 52}),
      key("Key E", "E", 3, 4, 264, 354, 100, 66, "E\nRMB", {226, 190, 52}),
      key("Key F", "F", 3, 8, 376, 354, 100, 66, "F\nSKMB", {226, 190, 52}),
      key("Key 8", "8, Keypad 8, Pad1 Up", 2, 1, 40, 436, 100, 66, "8\nSKC"),
      key("Key 9", "9, Keypad 9, Pad1 RB", 2, 2, 152, 436, 100, 66, "9\nSKE"),
      key("Key A", "A", 2, 4, 264, 436, 100, 66, "A\nJP", {226, 190, 52}),
      key("Key B", "B", 2, 8, 376, 436, 100, 66, "B\nJSR", {226, 190, 52}),
      key("Key 4", "4, Keypad 4, Pad1 Left", 1, 1, 40, 518, 100, 66, "4\nRC"),
      key("Key 5", "5, Keypad 5, Pad1 A", 1, 2, 152, 518, 100, 66, "5\nSC"),
      key("Key 6", "6, Keypad 6, Pad1 Right", 1, 4, 264, 518, 100, 66, "6\nASC"),
      key("Key 7", "7, Keypad 7, Pad1 LB", 1, 8, 376, 518, 100, 66, "7\nCBA"),
      key("Key 0", "0, Keypad 0, Pad1 Y", 0, 1, 40, 600, 100, 66, "0\nCLRA"),
      key("Key 1", "1, Keypad 1, Pad1 LT", 0, 2, 152, 600, 100, 66, "1\nLQID"),
      key("Key 2", "2, Keypad 2, Pad1 Down", 0, 4, 264, 600, 100, 66, "2\nCOMP"),
      key("Key 3", "3, Keypad 3, Pad1 RT", 0, 8, 376, 600, 100, 66, "3\nCAB"),
  };
  made.chip = devices::Cop400Model::Cop444;
  made.program = {"cop444l-jxy_n", "d557a5ede206fa0dff7b549acef9e0ef48e48c8a"};
  made.wire = wire_pocket_assistant;
  made.read = read_pocket_assistant;
  return made;
}

// ---- The Dimension ----

constexpr Scale kDimensionScale{5, 60, 44};

Outputs wire_dimension(const Pins& pins) {
  const std::uint32_t scan = pins.d | (static_cast<std::uint32_t>(pins.g) << 4);
  return {~scan & 0xFF, mirrored(pins.l), low_lines(scan, 0, 6), 0};
}
Inputs read_dimension(const Pins& pins, const Lines& lines) {
  Inputs in;
  in.in = static_cast<std::uint8_t>(~down(lines, pins.d | (static_cast<std::uint32_t>(pins.g) << 4), 0, 6) & 0x0F);
  return in;
}

CopGame make_dimension() {
  CopGame made;
  Game& game = made.game;
  game.id = "dimension";
  game.name = "The Dimension";
  game.maker = "SCAT";
  game.clock_hz = 1'500'000;
  game.cycles = 32;
  game.grids = 8;
  game.share = 8;
  game.width = 520;
  game.height = 700;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{70, 60, 52}, {"THE DIMENSION", {260, 160}, 18}, kDimensionScale, kDallasPrints});
  };
  add_lamps(game.lights, kDallasLamps, kDimensionScale);
  game.buttons = {
      key("Pi", "P", 4, 1, 40, 190, 100, 66, "Pi", {52, 98, 186}, kWhite),
      key("Square Root", "Q, Pad1 LStick", 4, 2, 152, 190, 100, 66, "Root", {52, 98, 186}, kWhite),
      key("Square", "S", 4, 4, 264, 190, 100, 66, "x2", {52, 98, 186}, kWhite),
      key("Clear", "Delete, Backspace, Pad1 X", 5, 8, 376, 190, 100, 66, "CE/C", {198, 44, 38}, kWhite),
      key("FDM", "F", 5, 1, 40, 272, 100, 66, "FDM", {52, 98, 186}, kWhite),
      key("Store", "M", 5, 2, 152, 272, 100, 66, "STO", {52, 98, 186}, kWhite),
      key("Recall", "R", 5, 4, 264, 272, 100, 66, "RCL", {52, 98, 186}, kWhite),
      key("Divide", "/, Keypad /", 4, 8, 376, 272, 100, 66, "/", {226, 190, 52}),
      key("Key 7", "7, Keypad 7, Pad1 LB", 3, 1, 40, 354, 100, 66, "7\n7/8"),
      key("Key 8", "8, Keypad 8, Pad1 Up", 3, 2, 152, 354, 100, 66, "8"),
      key("Key 9", "9, Keypad 9, Pad1 RB", 3, 4, 264, 354, 100, 66, "9"),
      key("Times", "X, Keypad *, Pad1 RStickRight", 3, 8, 376, 354, 100, 66, "x", {226, 190, 52}),
      key("Key 4", "4, Keypad 4, Pad1 Left", 2, 1, 40, 436, 100, 66, "4\n1/2"),
      key("Key 5", "5, Keypad 5, Pad1 A", 2, 2, 152, 436, 100, 66, "5\n5/8"),
      key("Key 6", "6, Keypad 6, Pad1 Right", 2, 4, 264, 436, 100, 66, "6\n3/4"),
      key("Minus", "-, Keypad -, Pad1 RStickDown", 2, 8, 376, 436, 100, 66, "-", {226, 190, 52}),
      key("Key 1", "1, Keypad 1, Pad1 LT", 1, 1, 40, 518, 100, 66, "1\n1/8"),
      key("Key 2", "2, Keypad 2, Pad1 Down", 1, 2, 152, 518, 100, 66, "2\n1/4"),
      key("Key 3", "3, Keypad 3, Pad1 RT", 1, 4, 264, 518, 100, 66, "3\n3/8"),
      key("Plus", "=, Keypad Plus, Pad1 RStickUp", 1, 8, 376, 518, 100, 66, "+", {226, 190, 52}),
      key("Key 0", "0, Keypad 0, Pad1 Y", 0, 1, 40, 600, 100, 66, "0"),
      key("Point", "., Keypad .", 0, 2, 152, 600, 100, 66, ".\nFt/In/Fr"),
      key("Sign", "N", 0, 4, 264, 600, 100, 66, "+/-"),
      key("Enter", "Return, Keypad Enter, Pad1 Start", 0, 8, 376, 600, 100, 66, "=", {60, 150, 72}, kWhite),
  };
  made.chip = devices::Cop400Model::Cop444;
  made.program = {"nmc27c16q", "f593b7bcd1b0217d3b7bce23a58271e651aa7b2e"};
  made.wire = wire_dimension;
  made.read = read_dimension;
  return made;
}

// ---- The Solution ----

constexpr Scale kSolutionScale{5, 60, 44};

Outputs wire_solution(const Pins& pins) {
  const std::uint32_t scan = pins.d | (static_cast<std::uint32_t>(pins.g) << 4);
  return {~scan & 0xFF, mirrored(pins.l), low_lines(scan, 0, 6), 0};
}
Inputs read_solution(const Pins& pins, const Lines& lines) {
  Inputs in;
  in.in = static_cast<std::uint8_t>(~down(lines, pins.d | (static_cast<std::uint32_t>(pins.g) << 4), 0, 6) & 0x0F);
  return in;
}

CopGame make_solution() {
  CopGame made;
  Game& game = made.game;
  game.id = "solution";
  game.name = "The Solution";
  game.maker = "SCAT";
  game.clock_hz = 1'500'000;
  game.cycles = 32;
  game.grids = 8;
  game.share = 8;
  game.width = 520;
  game.height = 700;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{48, 62, 78}, {"THE SOLUTION", {260, 160}, 18}, kSolutionScale, kDallasPrints});
  };
  add_lamps(game.lights, kDallasLamps, kSolutionScale);
  game.buttons = {
      key("Milli", "P", 4, 1, 40, 190, 100, 66, "Milli", {52, 98, 186}, kWhite),
      key("Micro", "U", 4, 2, 152, 190, 100, 66, "Micro", {52, 98, 186}, kWhite),
      key("Gram", "G, Pad1 LStick", 4, 4, 264, 190, 100, 66, "Gram", {52, 98, 186}, kWhite),
      key("Liter", "L", 4, 8, 376, 190, 100, 66, "Liter", {52, 98, 186}, kWhite),
      key("Known Volume", "V", 5, 1, 40, 272, 100, 66, "Known\nVol", {52, 98, 186}, kWhite),
      key("Known Weight", "W", 5, 2, 152, 272, 100, 66, "Known\nWt", {52, 98, 186}, kWhite),
      key("Dilution Wanted", "D", 5, 4, 264, 272, 100, 66, "Dil\nWanted", {52, 98, 186}, kWhite),
      key("Clear", "Delete, Backspace, Pad1 X", 5, 8, 376, 272, 100, 66, "CE/C", {198, 44, 38}, kWhite),
      key("Key 7", "7, Keypad 7, Pad1 LB", 3, 1, 40, 354, 100, 66, "7\nConc wtd"),
      key("Key 8", "8, Keypad 8, Pad1 Up", 3, 2, 152, 354, 100, 66, "8\nOrig conc"),
      key("Key 9", "9, Keypad 9, Pad1 RB", 3, 4, 264, 354, 100, 66, "9\nFmla wt"),
      key("Divide", "/, Keypad /", 3, 8, 376, 354, 100, 66, "/\nMolar", {226, 190, 52}),
      key("Key 4", "4, Keypad 4, Pad1 Left", 2, 1, 40, 436, 100, 66, "4\nDens wtd"),
      key("Key 5", "5, Keypad 5, Pad1 A", 2, 2, 152, 436, 100, 66, "5\nOrig dens"),
      key("Key 6", "6, Keypad 6, Pad1 Right", 2, 4, 264, 436, 100, 66, "6\nEq wt"),
      key("Times", "X, Keypad *, Pad1 RStickRight", 2, 8, 376, 436, 100, 66, "x\nNormal", {226, 190, 52}),
      key("Key 1", "1, Keypad 1, Pad1 LT", 1, 1, 40, 518, 100, 66, "1"),
      key("Key 2", "2, Keypad 2, Pad1 Down", 1, 2, 152, 518, 100, 66, "2\nAtoms"),
      key("Key 3", "3, Keypad 3, Pad1 RT", 1, 4, 264, 518, 100, 66, "3\nAtomic wt"),
      key("Minus", "-, Keypad -, Pad1 RStickDown", 1, 8, 376, 518, 100, 66, "-\n%", {226, 190, 52}),
      key("Key 0", "0, Keypad 0, Pad1 Y", 0, 1, 40, 600, 100, 66, "0"),
      key("Point", "., Keypad .", 0, 2, 152, 600, 100, 66, "."),
      key("Enter", "Return, Keypad Enter, Pad1 Start", 0, 4, 264, 600, 100, 66, "=", {60, 150, 72}, kWhite),
      key("Plus", "=, Keypad Plus, Pad1 RStickUp", 0, 8, 376, 600, 100, 66, "+\nppm", {226, 190, 52}),
  };
  made.chip = devices::Cop400Model::Cop444;
  made.program = {"etc2716q", "6d505fdc94028cbdf6445df9e9451156a9d5f372"};
  made.wire = wire_solution;
  made.read = read_solution;
  return made;
}

} // namespace

std::vector<const CopGame*> desk_games() {
  static const CopGame kDallas = make_dallas();
  static const CopGame kPocketAssistant = make_pocket_assistant();
  static const CopGame kDimension = make_dimension();
  static const CopGame kSolution = make_solution();
  return {&kDallas, &kPocketAssistant, &kDimension, &kSolution};
}

} // namespace vitrine::cores::cop400
