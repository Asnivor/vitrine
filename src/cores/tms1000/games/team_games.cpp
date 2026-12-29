// SPDX-License-Identifier: BSD-3-Clause AND CC0-1.0 AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/hh_tms1k.cpp (how the lights, buttons and loudspeakers are wired;
// BSD-3-Clause) and MAME @ db241df3f0 src/mame/layout/*.lay (where the lights and the print lie; CC0-1.0), of f2pbball,
// f3in1, cnfball, cnbaskb, tmvolleyb, ssports4, scruiser, playmaker, dxfootb, fingbowl, t7in1ss, ebaskb2, h2hboxing.
//
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Tables for Vitrine's own machine, with
// the buttons laid out anew.

// Team sports that Coleco, Conic, Entex, Fonas, Tiger, Tomy and U.S. Games sold, some with several in one case.

#include "cores/handhelds/faces.h"
#include "cores/handhelds/shapes.h"
#include "cores/tms1000/games/games.h"

#include <cstdint>
#include <vector>

namespace vitrine::cores::tms1000 {
namespace {

using namespace handhelds;
using Model = devices::Tms1000Model;
using P = Print::Shape;
using L = Lamp::Shape;
using Power = Button::Power;

// The line of the buttons that are wired to the supply: the program sees them whatever it asks for.
constexpr int kAlwaysRead = 19;

// ---- 2 Player Baseball ----

constexpr Print kTwoPlayerBaseballPrints[] = {
    {P::Box, 2.6, 3, 22.8, 28.6, {0, 97, 38}},
    {P::Text, 3.2, 17.9, 1.8, 1.2, {204, 204, 204}, "3RD"},
    {P::Box, 2.6, 3, 22.8, 1, {204, 204, 204}},
    {P::Box, 2.6, 2.6, 22.8, 1, {0, 0, 0}},
    {P::Box, 2.6, 0, 0.4, 31.6, {0, 0, 0}},
    {P::Text, 6.55, -1.7, 6.4, 1.2, {204, 204, 204}, "VISITOR"},
    {P::Box, 6.55, -0.5, 6.4, 3.65, {204, 204, 204}},
    {P::Box, 6.75, -0.3, 6, 3.25, {0, 0, 0}},
    {P::Text, 6.75, -0.3, 2, 0.7, {204, 204, 204}, "BALLS"},
    {P::Text, 8.75, -0.3, 2, 0.7, {204, 204, 204}, "STKS"},
    {P::Text, 10.85, -0.3, 2, 0.7, {204, 204, 204}, "AT BAT"},
    {P::Box, 8.65, -0.4, 0.2, 3.45, {204, 204, 204}},
    {P::Box, 10.65, -0.4, 0.2, 3.45, {204, 204, 204}},
    {P::Text, 18, -1.7, 6.4, 1.2, {204, 204, 204}, "HOME TEAM"},
    {P::Box, 18, -0.5, 6.4, 3.65, {204, 204, 204}},
    {P::Box, 18.2, -0.3, 6, 3.25, {0, 0, 0}},
    {P::Text, 18.2, -0.3, 2, 0.7, {204, 204, 204}, "AT BAT"},
    {P::Text, 20.2, -0.3, 2, 0.7, {204, 204, 204}, "OUTS"},
    {P::Text, 22.2, -0.3, 2, 0.7, {204, 204, 204}, "INGS"},
    {P::Box, 20.1, -0.4, 0.2, 3.45, {204, 204, 204}},
    {P::Box, 22.1, -0.4, 0.2, 3.45, {204, 204, 204}},
    {P::Text, 4.5, 8.1, 4, 0.7, {204, 204, 204}, "FLY OUT"},
    {P::Text, 7.5, 7.1, 4, 0.7, {204, 204, 204}, "HOME RUN"},
    {P::Text, 10.5, 6.1, 4, 0.7, {204, 204, 204}, "GR. OUT"},
    {P::Text, 4.5, 11.1, 4, 0.7, {204, 204, 204}, "TRIPLE"},
    {P::Text, 7.5, 10.1, 4, 0.7, {204, 204, 204}, "GR. OUT"},
    {P::Text, 10.5, 9.1, 4, 0.7, {204, 204, 204}, "SINGLE"},
    {P::Text, 16.5, 6.1, 4, 0.7, {204, 204, 204}, "FLY OUT"},
    {P::Text, 19.5, 7.1, 4, 0.7, {204, 204, 204}, "FLY OUT"},
    {P::Text, 22.5, 8.1, 4, 0.7, {204, 204, 204}, "DOUBLE"},
    {P::Text, 16.5, 9.1, 4, 0.7, {204, 204, 204}, "SINGLE"},
    {P::Text, 19.5, 10.1, 4, 0.7, {204, 204, 204}, "SINGLE"},
    {P::Text, 22.5, 11.1, 4, 0.7, {204, 204, 204}, "GR. OUT"},
    {P::Text, 14, 13.2, 3, 1.2, {204, 204, 204}, "P"},
    {P::Text, 14, 7, 3, 1.2, {204, 204, 204}, "2ND"},
    {P::Text, 6.8, 24, 2.2, 1, {204, 204, 204}, "FOUL"},
    {P::Text, 22.1, 24, 2.2, 1, {204, 204, 204}, "FOUL"},
    {P::Text, 8.8, 27, 3, 1, {204, 204, 204}, "CURVE"},
    {P::Text, 9.2, 30, 3, 1, {204, 204, 204}, "BALL"},
    {P::Text, 19.3, 27, 3, 1, {204, 204, 204}, "CURVE"},
    {P::Text, 18.9, 30, 3, 1, {204, 204, 204}, "BALL"},
    {P::Box, 11.8, 26.8, 1.4, 4.4, {204, 204, 204}},
    {P::Box, 12, 27, 1, 4, {0, 97, 38}},
    {P::Box, 17.8, 26.8, 1.4, 4.4, {204, 204, 204}},
    {P::Box, 18, 27, 1, 4, {0, 97, 38}},
    {P::Box, 14.5, 26.5, 2, 2.5, {204, 204, 204}},
    {P::Disc, 14.5, 14.5, 2, 2, {0, 0, 0}},
    {P::Box, 14.97, 15.5, 1.06, 12, {0, 0, 0}},
    {P::Box, 14.25, 10.25, 2.5, 1, {0, 0, 0}},
    {P::Box, 7.25, 17.25, 1, 2.5, {0, 0, 0}},
    {P::Box, 22.75, 17.25, 1, 2.5, {0, 0, 0}},
    {P::Box, 14, 25.5, 3, 1, {0, 0, 0}},
    {P::Box, 14.5, 26.5, 1.77, 0.25, {204, 204, 204}},
    {P::Box, 14.5, 26.5, 0.25, 1.2, {204, 204, 204}},
    {P::Box, 16.25, 26.5, 0.25, 1, {204, 204, 204}},
    {P::Box, 16.25, 26.5, 0.2, 1.2, {204, 204, 204}},
};
constexpr Lamp kTwoPlayerBaseballLamps[] = {
    {8, 0, L::Digit, 7, 0.5, 1.5, 2.25},
    {7, 0, L::Digit, 9, 0.5, 1.5, 2.25},
    {8, 7, L::Disc, 11.25, 1.15, 1, 1},
    {6, 7, L::Disc, 18.7, 1.15, 1, 1},
    {6, 0, L::Digit, 20.45, 0.5, 1.5, 2.25},
    {5, 0, L::Digit, 22.45, 0.5, 1.5, 2.25},
    {0, 3, L::Disc, 6, 7, 1, 1},
    {3, 2, L::Disc, 9, 6, 1, 1},
    {2, 3, L::Disc, 12, 5, 1, 1},
    {1, 2, L::Disc, 6, 10, 1, 1},
    {2, 2, L::Disc, 9, 9, 1, 1},
    {1, 3, L::Disc, 12, 8, 1, 1},
    {0, 4, L::Disc, 18, 5, 1, 1},
    {0, 5, L::Disc, 21, 6, 1, 1},
    {3, 4, L::Disc, 24, 7, 1, 1},
    {1, 4, L::Disc, 18, 8, 1, 1},
    {3, 3, L::Disc, 21, 9, 1, 1},
    {2, 4, L::Disc, 24, 10, 1, 1},
    {1, 7, L::Disc, 15, 9, 1, 1},
    {1, 0, L::Disc, 12, 12, 1, 1},
    {2, 1, L::Disc, 18, 12, 1, 1},
    {1, 1, L::Disc, 9, 15, 1, 1},
    {4, 7, L::Disc, 15, 15, 1, 1},
    {2, 0, L::Disc, 21, 15, 1, 1},
    {0, 7, L::Disc, 6, 18, 1, 1},
    {4, 0, L::Disc, 15, 18, 1, 1},
    {2, 7, L::Disc, 24, 18, 1, 1},
    {0, 0, L::Disc, 9, 21, 1, 1},
    {4, 1, L::Disc, 15, 21, 1, 1},
    {3, 1, L::Disc, 21, 21, 1, 1},
    {0, 2, L::Disc, 9, 24, 1, 1},
    {0, 1, L::Disc, 12, 24, 1, 1},
    {4, 2, L::Disc, 15, 24, 1, 1},
    {3, 0, L::Disc, 18, 24, 1, 1},
    {1, 5, L::Disc, 21, 24, 1, 1},
    {4, 4, L::Disc, 12, 27, 1, 1},
    {3, 7, L::Disc, 15, 27, 1, 1},
    {4, 3, L::Disc, 18, 27, 1, 1},
    {4, 6, L::Disc, 12, 30, 1, 1},
    {3, 5, L::Disc, 15, 30, 1, 1},
    {4, 5, L::Disc, 18, 30, 1, 1},
};
constexpr Scale kTwoPlayerBaseballScale{22.59, -6.3, 46.1};

Game::Outputs wire_two_player_baseball(std::uint32_t r, std::uint32_t o) {
  const std::uint32_t lamps = ((o >> 1) & 0x7F) | ((o & 1) << 7);
  return {r & 0x1FF, lamps, ((r >> 4) & 1) | ((r >> 8) & 6), binary_speaker((r & 0x600) == 0x600 ? r : 0)};
}

TiGame make_two_player_baseball() {
  TiGame made;
  Game& game = made.game;
  game.id = "f2pbball";
  game.name = "2 Player Baseball";
  game.maker = "Fonas";
  game.clock_hz = 325'000;
  game.cycles = kPeriods;
  game.grids = 9;
  game.share = 11;
  game.width = 620;
  game.height = 1000;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface,
              {{32, 34, 38}, {"2 PLAYER BASEBALL", {310, 790}, 14}, kTwoPlayerBaseballScale, kTwoPlayerBaseballPrints});
  };
  add_lamps(game.lights, kTwoPlayerBaseballLamps, kTwoPlayerBaseballScale);
  game.buttons = {
      key("P2 Slow", "Q, Pad2 X", 2, 2, 19, 840, 74.6, 64, "Slow"),
      key("P2 Curve Right", "E, Pad2 B", 2, 4, 103.6, 840, 74.6, 64, "Curve"),
      key("P2 Fast", "W, Pad2 A", 2, 8, 188.1, 840, 74.6, 64, "Fast", {198, 44, 38}, kWhite),
      key("P2 Pick Off", "R, Pad2 Y", 0, 1, 272.7, 840, 74.6, 64, "Pick\nOff", {226, 190, 52}),
      key("P1 Swing", "Space, Pad1 A", 1, 8, 441.9, 840, 74.6, 64, "Swing", {198, 44, 38}, kWhite),
      key("P1 Pitch", "N, Pad1 Y", 1, 4, 526.4, 840, 74.6, 64, "Pitch"),
      key("P1 Steal", "S, Pad1 B", 1, 2, 441.9, 912, 74.6, 64, "Steal", {226, 190, 52}),
      key("P1 Score", "Tab, Pad1 Back", 1, 1, 526.4, 912, 74.6, 64, "Score"),
      key("P1 Reset", "Delete, Pad1 Start", 2, 1, 20, 920, 110, 50, "Reset"),
  };
  game.switches = {
      slide("Players Dial", "P, Pad1 RStick", "Players", {{"1", 0, 4}, {"Practice", 0, 0}, {"2", 0, 8}}, 180, 944, 190,
            16),
  };
  made.chip = Model::Tms1000;
  made.program = {"mp0154", 1024, "b2de32e83ab447b22d6828f0081843f364040b01"};
  made.output_array = {"tms1000_f2pbball_output.pla", 365, "db969b22475f37f083c3594f5e4f5759048377b8"};
  made.wire = wire_two_player_baseball;
  return made;
}

// ---- 3 in 1: Football, Basketball, Soccer ----

constexpr Print kThreeInOnePrints[] = {
    {P::Box, -0.5, 2.6, 30, 5.4, {8, 8, 10}},
    {P::Box, -0.5, 8.6, 30, 14.6, {8, 8, 10}},
    {P::Box, 2.95, 8.6, 0.08, 14.6, {70, 70, 74}},
    {P::Box, 6.95, 8.6, 0.08, 14.6, {70, 70, 74}},
    {P::Box, 10.95, 8.6, 0.08, 14.6, {70, 70, 74}},
    {P::Box, 14.95, 8.6, 0.08, 14.6, {70, 70, 74}},
    {P::Box, 18.95, 8.6, 0.08, 14.6, {70, 70, 74}},
    {P::Box, 22.95, 8.6, 0.08, 14.6, {70, 70, 74}},
    {P::Text, 0, 4.5, 7, 1.6, {214, 214, 210}, "SCORE"},
    {P::Text, 22, 4.5, 7, 1.6, {214, 214, 210}, "TIME"},
};
constexpr Lamp kThreeInOneLamps[] = {
    {6, 0, L::Digit, 8, 4, 2, 3},
    {7, 0, L::Digit, 10, 4, 2, 3},
    {8, 0, L::Digit, 17, 4, 2, 3},
    {9, 0, L::Digit, 19, 4, 2, 3},
    {0, 0, L::Disc, -0.05, 9.95, 1.1, 1.1},
    {0, 1, L::Disc, 3.95, 9.95, 1.1, 1.1},
    {0, 2, L::Disc, 7.95, 9.95, 1.1, 1.1},
    {0, 3, L::Disc, 11.95, 9.95, 1.1, 1.1},
    {0, 4, L::Disc, 15.95, 9.95, 1.1, 1.1},
    {0, 5, L::Disc, 19.95, 9.95, 1.1, 1.1},
    {0, 6, L::Disc, 23.95, 9.95, 1.1, 1.1},
    {0, 7, L::Disc, 27.95, 9.95, 1.1, 1.1},
    {1, 0, L::Disc, -0.05, 12.95, 1.1, 1.1},
    {1, 1, L::Disc, 3.95, 12.95, 1.1, 1.1},
    {1, 2, L::Disc, 7.95, 12.95, 1.1, 1.1},
    {1, 3, L::Disc, 11.95, 12.95, 1.1, 1.1},
    {1, 4, L::Disc, 15.95, 12.95, 1.1, 1.1},
    {1, 5, L::Disc, 19.95, 12.95, 1.1, 1.1},
    {1, 6, L::Disc, 23.95, 12.95, 1.1, 1.1},
    {1, 7, L::Disc, 27.95, 12.95, 1.1, 1.1},
    {2, 0, L::Disc, -0.05, 15.95, 1.1, 1.1},
    {2, 1, L::Disc, 3.95, 15.95, 1.1, 1.1},
    {2, 2, L::Disc, 7.95, 15.95, 1.1, 1.1},
    {2, 3, L::Disc, 11.95, 15.95, 1.1, 1.1},
    {2, 4, L::Disc, 15.95, 15.95, 1.1, 1.1},
    {2, 5, L::Disc, 19.95, 15.95, 1.1, 1.1},
    {2, 6, L::Disc, 23.95, 15.95, 1.1, 1.1},
    {2, 7, L::Disc, 27.95, 15.95, 1.1, 1.1},
    {3, 0, L::Disc, -0.05, 18.95, 1.1, 1.1},
    {3, 1, L::Disc, 3.95, 18.95, 1.1, 1.1},
    {3, 2, L::Disc, 7.95, 18.95, 1.1, 1.1},
    {3, 3, L::Disc, 11.95, 18.95, 1.1, 1.1},
    {3, 4, L::Disc, 15.95, 18.95, 1.1, 1.1},
    {3, 5, L::Disc, 19.95, 18.95, 1.1, 1.1},
    {3, 6, L::Disc, 23.95, 18.95, 1.1, 1.1},
    {3, 7, L::Disc, 27.95, 18.95, 1.1, 1.1},
    {4, 0, L::Disc, -0.05, 21.95, 1.1, 1.1},
    {4, 1, L::Disc, 3.95, 21.95, 1.1, 1.1},
    {4, 2, L::Disc, 7.95, 21.95, 1.1, 1.1},
    {4, 3, L::Disc, 11.95, 21.95, 1.1, 1.1},
    {4, 4, L::Disc, 15.95, 21.95, 1.1, 1.1},
    {4, 5, L::Disc, 19.95, 21.95, 1.1, 1.1},
    {4, 6, L::Disc, 23.95, 21.95, 1.1, 1.1},
    {4, 7, L::Disc, 27.95, 21.95, 1.1, 1.1},
};
constexpr Scale kThreeInOneScale{25.59, 28.9, -51.4};

Game::Outputs wire_three_in_one(std::uint32_t r, std::uint32_t o) {
  return {r & 0x3DF, o & 0xFF, (r & 7) | ((r >> 1) & 8), binary_speaker(r & 0x400)};
}

TiGame make_three_in_one() {
  TiGame made;
  Game& game = made.game;
  game.id = "f3in1";
  game.name = "3 in 1: Football, Basketball, Soccer";
  game.maker = "Fonas";
  game.clock_hz = 2'400'000;
  game.cycles = 48;
  game.grids = 10;
  game.share = 12;
  game.width = 800;
  game.height = 820;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{120, 34, 30}, {"3 IN 1", {400, 572}, 18}, kThreeInOneScale, kThreeInOnePrints});
  };
  add_lamps(game.lights, kThreeInOneLamps, kThreeInOneScale);
  game.buttons = {
      key("P Button", "Space, Pad1 A", 0, 1, 19, 600, 100.3, 58, "P", {198, 44, 38}, kWhite),
      key("K Button", "K, Pad1 B", 0, 2, 129.3, 600, 100.3, 58, "K", {226, 190, 52}),
      key("D Button", "D, Pad1 X", 0, 4, 239.6, 600, 100.3, 58, "D"),
      key("P1 Up", "Up, Pad1 Up, Pad1 LStickUp", 1, 2, 570.4, 600, 100.3, 58, "^"),
      key("P1 Left", "Left, Pad1 Left, Pad1 LStickLeft", 2, 1, 460.1, 666, 100.3, 58, "<"),
      key("P1 Right", "Right, Pad1 Right, Pad1 LStickRight", 2, 2, 680.7, 666, 100.3, 58, ">"),
      key("P1 Down", "Down, Pad1 Down, Pad1 LStickDown", 1, 1, 570.4, 732, 100.3, 58, "V"),
  };
  game.switches = {
      slide("Game Switch", "1, Pad1 Back", "Game", {{"Football", 3, 2}, {"Basket", 3, 4}, {"Soccer", 3, 8}}, 20, 706,
            240, 16),
      slide("Skill Switch", "2, Pad1 LT", "Skill level", {{"Reg", kAlwaysRead, 0, 48}, {"Prof", kAlwaysRead, 16, 36}},
            20, 758, 110, 16),
  };
  made.chip = Model::Tms1100;
  made.program = {"mp1185", 2048, "2249890e3a259095193b4331ca88c29ccd81eefe"};
  made.output_array = {"tms1100_f3in1_output.pla", 365, "f766397d84f038be96e83d40989195c98ddcb1d9"};
  made.wire = wire_three_in_one;
  return made;
}

// ---- Electronic Football (Conic) ----

constexpr Print kConicFootballPrints[] = {
    {P::Box, 1, -1, 182, 111, {26, 128, 51}},
    {P::Box, 2, 0, 179, 48, {204, 204, 204}},
    {P::Box, 4, 11, 175, 26, {0, 0, 0}},
    {P::Box, 58, 1, 2, 46, {204, 204, 204}},
    {P::Box, 123, 1, 2, 46, {204, 204, 204}},
    {P::Text, 6, 1, 50, 9, {178, 51, 76}, "DOWN"},
    {P::Text, 59.5, 1, 64, 9, {178, 51, 76}, "FIELD POSITION"},
    {P::Text, 127.5, 1, 48, 9, {178, 51, 76}, "YARDS TO GO"},
    {P::Text, 6, 38, 50, 9, {178, 51, 76}, "HOME"},
    {P::Text, 56.5, 38, 70, 9, {178, 51, 76}, "TIME REMAINING"},
    {P::Text, 126.5, 38, 50, 9, {178, 51, 76}, "VISITOR"},
    {P::Box, 1, 53, 182, 54, {204, 204, 204}},
    {P::Box, 2, 55, 19, 50, {0, 0, 0}},
    {P::Box, 22, 55, 19, 50, {0, 0, 0}},
    {P::Box, 42, 55, 19, 50, {0, 0, 0}},
    {P::Box, 62, 55, 19, 50, {0, 0, 0}},
    {P::Box, 82, 55, 19, 50, {0, 0, 0}},
    {P::Box, 102, 55, 19, 50, {0, 0, 0}},
    {P::Box, 122, 55, 19, 50, {0, 0, 0}},
    {P::Box, 142, 55, 19, 50, {0, 0, 0}},
    {P::Box, 162, 55, 19, 50, {0, 0, 0}},
    {P::Box, 1, 71, 182, 1, {204, 204, 204}},
    {P::Box, 1, 88, 182, 1, {204, 204, 204}},
    {P::Box, 3.5, 56, 16, 48, {0, 0, 0}},
    {P::Box, 23.5, 56, 16, 48, {0, 0, 0}},
    {P::Box, 43.5, 56, 16, 48, {0, 0, 0}},
    {P::Box, 63.5, 56, 16, 48, {0, 0, 0}},
    {P::Box, 83.5, 56, 16, 48, {0, 0, 0}},
    {P::Box, 103.5, 56, 16, 48, {0, 0, 0}},
    {P::Box, 123.5, 56, 16, 48, {0, 0, 0}},
    {P::Box, 143.5, 56, 16, 48, {0, 0, 0}},
    {P::Box, 163.5, 56, 16, 48, {0, 0, 0}},
};
constexpr Lamp kConicFootballLamps[] = {
    {7, 0, L::Digit, 21, 16, 12, 16},
    {6, 0, L::Digit, 37, 16, 12, 16},
    {5, 0, L::DigitAndPoint, 69, 16, 12, 16},
    {4, 0, L::DigitAndPoint, 85, 16, 12, 16},
    {3, 0, L::DigitAndPoint, 101, 16, 12, 16},
    {1, 0, L::Digit, 133, 16, 12, 16},
    {0, 0, L::Digit, 149, 16, 12, 16},
    {8, 10, L::Box, 7, 62, 9, 2},
    {8, 9, L::Box, 7, 79, 9, 2},
    {8, 8, L::Box, 7, 96, 9, 2},
    {7, 10, L::Box, 27, 62, 9, 2},
    {7, 9, L::Box, 27, 79, 9, 2},
    {7, 8, L::Box, 27, 96, 9, 2},
    {6, 10, L::Box, 47, 62, 9, 2},
    {6, 9, L::Box, 47, 79, 9, 2},
    {6, 8, L::Box, 47, 96, 9, 2},
    {5, 10, L::Box, 67, 62, 9, 2},
    {5, 9, L::Box, 67, 79, 9, 2},
    {5, 8, L::Box, 67, 96, 9, 2},
    {4, 10, L::Box, 87, 62, 9, 2},
    {4, 9, L::Box, 87, 79, 9, 2},
    {4, 8, L::Box, 87, 96, 9, 2},
    {3, 10, L::Box, 107, 62, 9, 2},
    {3, 9, L::Box, 107, 79, 9, 2},
    {3, 8, L::Box, 107, 96, 9, 2},
    {2, 10, L::Box, 127, 62, 9, 2},
    {2, 9, L::Box, 127, 79, 9, 2},
    {2, 8, L::Box, 127, 96, 9, 2},
    {1, 10, L::Box, 147, 62, 9, 2},
    {1, 9, L::Box, 147, 79, 9, 2},
    {1, 8, L::Box, 147, 96, 9, 2},
    {0, 10, L::Box, 167, 62, 9, 2},
    {0, 9, L::Box, 167, 79, 9, 2},
    {0, 8, L::Box, 167, 96, 9, 2},
};
constexpr Scale kConicFootballScale{4.26, 7.7, 14.3};

Game::Outputs wire_conic_football(std::uint32_t r, std::uint32_t o) {
  return {~(r >> 16) & 0x1FF, (o & 0xFF) | ((r << 6) & 0x700), (r >> 9) & 3,
          two_pin_speaker((r & 0x40) != 0, (r & 0x80) != 0)};
}

TiGame make_conic_football() {
  TiGame made;
  Game& game = made.game;
  game.id = "cnfball";
  game.name = "Electronic Football (Conic)";
  game.maker = "Conic";
  game.clock_hz = 350'000;
  game.cycles = kPeriods;
  game.grids = 9;
  game.share = 11;
  game.width = 800;
  game.height = 760;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface,
              {{26, 128, 51}, {"ELECTRONIC FOOTBALL", {400, 520}, 20}, kConicFootballScale, kConicFootballPrints});
  };
  add_lamps(game.lights, kConicFootballLamps, kConicFootballScale);
  game.buttons = {
      key("Kick", "K, Pad1 B", 1, 1, 19, 556, 118.7, 56, "Kick", {226, 190, 52}),
      key("P1 Status", "Return, Pad1 Start", 1, 4, 147.7, 556, 118.7, 56, "Status"),
      key("P1 Up", "Up, Pad1 Up, Pad1 LStickUp", 0, 1, 533.7, 556, 118.7, 56, "^"),
      key("P1 Score", "Tab, Pad1 Back", 1, 2, 147.7, 620, 118.7, 56, "Score"),
      key("P1 Right", "Right, Pad1 Right, Pad1 LStickRight", 0, 4, 662.3, 620, 118.7, 56, ">"),
      key("P1 Down", "Down, Pad1 Down, Pad1 LStickDown", 0, 2, 533.7, 684, 118.7, 56, "V"),
  };
  game.switches = {
      slide("Skill Switch", "2, Pad1 LT", "Skill level", {{"Coll", 1, 8}, {"Prof", 1, 0}}, 160, 712, 70, 16),
  };
  made.chip = Model::Tms1000;
  made.program = {"mp0170", 1024, "fea6ae03c4ef329d825f8688e6854df15023d47e"};
  made.output_array = {"tms1000_cnfball_output.pla", 365, "b4cf450e4d895eddb67448aa69e4f18a5a84e033"};
  made.extra = Extra::Shifter;
  made.tied_output = 0x1;
  made.tied_input = 0x8;
  made.wire = wire_conic_football;
  return made;
}

// ---- Electronic Basketball (Conic) ----

constexpr Print kConicBasketballPrints[] = {
    {P::Text, 1, 1, 8, 2, {204, 204, 204}, "TIME"}, {P::Text, 13, 1, 8, 2, {204, 204, 204}, "SCORE"},
    {P::Box, 2.6, 4, 17.4, 12.9, {204, 204, 204}},  {P::Box, 2.6, 4.2, 17.2, 12.6, {0, 0, 0}},
    {P::Disc, 5, 8.5, 4, 4, {204, 204, 204}},       {P::Disc, 5.2, 8.7, 3.6, 3.6, {0, 0, 0}},
    {P::Box, 4, 9.05, 4, 0.2, {0, 0, 0}},           {P::Box, 4, 9.95, 4, 0.2, {0, 0, 0}},
    {P::Box, 4, 10.85, 4, 0.2, {0, 0, 0}},          {P::Box, 4, 11.75, 4, 0.2, {0, 0, 0}},
    {P::Box, 6.9, 8.6, 0.2, 3.8, {204, 204, 204}},  {P::Box, 2.6, 8.5, 4.5, 0.2, {204, 204, 204}},
    {P::Box, 2.6, 12.3, 4.5, 0.2, {204, 204, 204}}, {P::Disc, 17.8, 8.5, 4, 4, {204, 204, 204}},
    {P::Disc, 18, 8.7, 3.6, 3.6, {0, 0, 0}},        {P::Box, 19.8, 8.4, 0.2, 4.2, {204, 204, 204}},
};
constexpr Lamp kConicBasketballLamps[] = {
    {8, 0, L::Digit, 9.67, 1, 1.33, 2},        {7, 0, L::Digit, 11, 1, 1.33, 2},
    {6, 0, L::Disc, 3.08, 5.08, 0.84, 0.84},   {6, 1, L::Disc, 6.08, 5.08, 0.84, 0.84},
    {6, 2, L::Disc, 9.08, 5.08, 0.84, 0.84},   {6, 3, L::Disc, 12.08, 5.08, 0.84, 0.84},
    {6, 4, L::Disc, 15.08, 5.08, 0.84, 0.84},  {6, 5, L::Disc, 18.08, 5.08, 0.84, 0.84},
    {5, 0, L::Disc, 3.08, 7.58, 0.84, 0.84},   {5, 1, L::Disc, 6.08, 7.58, 0.84, 0.84},
    {5, 2, L::Disc, 9.08, 7.58, 0.84, 0.84},   {5, 3, L::Disc, 12.08, 7.58, 0.84, 0.84},
    {5, 4, L::Disc, 15.08, 7.58, 0.84, 0.84},  {5, 5, L::Disc, 18.08, 7.58, 0.84, 0.84},
    {4, 0, L::Disc, 3.08, 10.08, 0.84, 0.84},  {4, 1, L::Disc, 6.08, 10.08, 0.84, 0.84},
    {4, 2, L::Disc, 9.08, 10.08, 0.84, 0.84},  {4, 3, L::Disc, 12.08, 10.08, 0.84, 0.84},
    {4, 4, L::Disc, 15.08, 10.08, 0.84, 0.84}, {4, 5, L::Disc, 18.08, 10.08, 0.84, 0.84},
    {3, 0, L::Disc, 3.08, 12.58, 0.84, 0.84},  {3, 1, L::Disc, 6.08, 12.58, 0.84, 0.84},
    {3, 2, L::Disc, 9.08, 12.58, 0.84, 0.84},  {3, 3, L::Disc, 12.08, 12.58, 0.84, 0.84},
    {3, 4, L::Disc, 15.08, 12.58, 0.84, 0.84}, {3, 5, L::Disc, 18.08, 12.58, 0.84, 0.84},
    {2, 0, L::Disc, 3.08, 15.08, 0.84, 0.84},  {2, 1, L::Disc, 6.08, 15.08, 0.84, 0.84},
    {2, 2, L::Disc, 9.08, 15.08, 0.84, 0.84},  {2, 3, L::Disc, 12.08, 15.08, 0.84, 0.84},
    {2, 4, L::Disc, 15.08, 15.08, 0.84, 0.84}, {2, 5, L::Disc, 18.08, 15.08, 0.84, 0.84},
};
constexpr Scale kConicBasketballScale{36.97, -17.8, -4.8};

Game::Outputs wire_conic_basketball(std::uint32_t r, std::uint32_t o) {
  return {r & 0x1FC, o & 0x7F, ((r >> 8) & 4) | (r & 3), binary_speaker(r & 0x200)};
}

TiGame make_conic_basketball() {
  TiGame made;
  Game& game = made.game;
  game.id = "cnbaskb";
  game.name = "Electronic Basketball (Conic)";
  game.maker = "Conic";
  game.clock_hz = 375'000;
  game.cycles = kPeriods;
  game.grids = 9;
  game.share = 11;
  game.width = 800;
  game.height = 890;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(
        surface,
        {{150, 64, 30}, {"ELECTRONIC BASKETBALL", {400, 648}, 18}, kConicBasketballScale, kConicBasketballPrints});
  };
  add_lamps(game.lights, kConicBasketballLamps, kConicBasketballScale);
  game.buttons = {
      key("P1 Up", "Up, Pad1 Up, Pad1 LStickUp", 1, 2, 533.7, 680, 118.7, 58, "^"),
      key("P1 Shoot", "Space, Pad1 A", 0, 2, 77.7, 746, 130, 58, "Shoot", {198, 44, 38}, kWhite),
      key("P1 Left", "Left, Pad1 Left, Pad1 LStickLeft", 1, 8, 405, 746, 118.7, 58, "<"),
      key("P1 Right", "Right, Pad1 Right, Pad1 LStickRight", 1, 1, 662.3, 746, 118.7, 58, ">"),
      key("P1 Down", "Down, Pad1 Down, Pad1 LStickDown", 1, 4, 533.7, 812, 118.7, 58, "V"),
  };
  game.switches = {
      slide("Skill Switch", "2, Pad1 LT", "Skill level", {{"Am", 0, 0}, {"Pro", 0, 1}}, 60, 850, 70, 16),
  };
  made.chip = Model::Tms1000;
  made.program = {"mp0907", 1024, "744ca60bb853a2785184042e747530a9e02488f8"};
  made.output_array = {"tms1000_cnbaskb_output.pla", 365, "8356112da71b351420a88d7e394e7d03e429368c"};
  made.tied_output = 0x400;
  made.tied_input = 0x1;
  made.wire = wire_conic_basketball;
  return made;
}

// ---- Volleyball ----

constexpr Print kVolleyballPrints[] = {
    {P::Box, 62, 10, 176, 280, {209, 84, 26}},
    {P::Box, 80, 35, 140, 230, {209, 209, 209}},
    {P::Box, 82, 37, 136, 226, {0, 0, 0}},
    {P::Box, 85, 40, 130, 220, {153, 153, 153}},
    {P::Box, 81, 149, 138, 2, {209, 209, 209}},
    {P::Text, 24, 125, 9, 50, {209, 209, 209}, "SCORE"},
    {P::Box, 33, 127.5, 43, 45, {209, 209, 209}},
    {P::Box, 35, 129.5, 39, 41, {0, 0, 0}},
    {P::Box, 63.5, 128.5, 2, 43, {209, 209, 209}},
    {P::Box, 64.5, 149, 10.5, 2, {209, 209, 209}},
    {P::Text, 181, 268, 30, 7, {209, 209, 209}, "SERVE"},
    {P::Text, 89, 25, 30, 7, {209, 209, 209}, "SERVE"},
    {P::Box, 232.5, 35, 4.5, 230, {0, 0, 0}},
    {P::Text, 232.5, 135, 4.5, 30, {209, 209, 209}, "SCORE"},
};
constexpr Lamp kVolleyballLamps[] = {
    {2, 5, L::Disc, 99.33, 216.32, 9.35, 9.35},  {2, 4, L::Disc, 145.32, 216.32, 9.35, 9.35},
    {2, 3, L::Disc, 191.32, 216.32, 9.35, 9.35}, {2, 0, L::Disc, 99.33, 160.32, 9.35, 9.35},
    {2, 1, L::Disc, 145.32, 160.32, 9.35, 9.35}, {2, 2, L::Disc, 191.32, 160.32, 9.35, 9.35},
    {1, 2, L::Disc, 99.33, 130.32, 9.35, 9.35},  {1, 1, L::Disc, 145.32, 130.32, 9.35, 9.35},
    {1, 0, L::Disc, 191.32, 130.32, 9.35, 9.35}, {1, 3, L::Disc, 99.33, 74.33, 9.35, 9.35},
    {1, 4, L::Disc, 145.32, 74.33, 9.35, 9.35},  {1, 5, L::Disc, 191.32, 74.33, 9.35, 9.35},
    {2, 7, L::Disc, 65.08, 155.57, 9.35, 9.35},  {1, 7, L::Disc, 65.08, 135.07, 9.35, 9.35},
    {0, 0, L::Digit, 49, 140, 13, 19},           {0, 7, L::Box, 44.06, 142.66, 1.56, 6.27},
    {0, 7, L::Box, 44.06, 150.07, 1.56, 6.27},
};
constexpr Scale kVolleyballScale{2.22, -8.9, -7.8};

Game::Outputs wire_volleyball(std::uint32_t r, std::uint32_t o) {
  return {(r >> 4) & 7, o & 0xFF, (r & 0x0F) | ((r >> 3) & 0x70), binary_speaker(r & 0x400)};
}

TiGame make_volleyball() {
  TiGame made;
  Game& game = made.game;
  game.id = "tmvolleyb";
  game.name = "Volleyball";
  game.maker = "Tomy";
  game.clock_hz = 325'000;
  game.cycles = kPeriods;
  game.grids = 3;
  game.share = 5;
  game.width = 560;
  game.height = 1010;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) { draw_face(surface, {{206, 86, 30}, {}, kVolleyballScale, kVolleyballPrints}); };
  add_lamps(game.lights, kVolleyballLamps, kVolleyballScale);
  game.buttons = {
      key("P2 Back Left", "A, Pad2 LB", 1, 1, 19, 690, 66, 66, "Back", {226, 190, 52}),
      key("P2 Back Middle", "S, Pad2 A", 1, 2, 95, 690, 66, 66, "Back", {226, 190, 52}),
      key("P2 Back Right", "D, Pad2 RB", 1, 4, 171, 690, 66, 66, "Back", {226, 190, 52}),
      key("P1 Back Left", "J, Pad1 LB", 3, 4, 323, 690, 66, 66, "Back", {226, 190, 52}),
      key("P1 Back Middle", "K, Pad1 A", 3, 2, 399, 690, 66, 66, "Back", {226, 190, 52}),
      key("P1 Back Right", "L, Pad1 RB", 3, 1, 475, 690, 66, 66, "Back", {226, 190, 52}),
      key("P2 Net Left", "Z, Pad2 X", 0, 4, 19, 764, 66, 66, "Net"),
      key("P2 Net Middle", "X, Pad2 Y", 0, 2, 95, 764, 66, 66, "Net"),
      key("P2 Net Right", "C, Pad2 B", 0, 1, 171, 764, 66, 66, "Net"),
      key("P1 Net Left", "U, Pad1 X", 2, 1, 323, 764, 66, 66, "Net"),
      key("P1 Net Middle", "I, Pad1 Y", 2, 2, 399, 764, 66, 66, "Net"),
      key("P1 Net Right", "O, Pad1 B", 2, 4, 475, 764, 66, 66, "Net"),
      key("P2 Serve", "Tab, Pad2 Start", 2, 8, 19, 838, 66, 66, "Serve", {198, 44, 38}, kWhite),
      key("Show Score", "Return, Pad1 LStick", 1, 8, 95, 838, 66, 66, "Score"),
      key("P1 Serve", "Space, Pad1 Start", 3, 8, 475, 838, 66, 66, "Serve", {198, 44, 38}, kWhite),
  };
  game.switches = {
      slide("Players Dial", "P, Pad1 RStick", "Players", {{"1", 6, 8}, {"2", 6, 0}}, 170, 960, 80, 16),
      slide("Game Switch", "1, Pad1 Back", "Game", {{"1", 5, 2}, {"2", 4, 1}}, 310, 960, 80, 16),
  };
  made.chip = Model::Tms1000;
  made.program = {"mp0159_tomy_volley", 1024, "90f222d6a3bef7b27709ef2816c15867921a8d4c"};
  made.output_array = {"tms1000_tmvolleyb_output.pla", 365, "d90656a7884b37c7fd49989f8d38dd376b74557b"};
  made.wire = wire_volleyball;
  return made;
}

// ---- Super Sports-4 ----

constexpr Print kSuperSports4Prints[] = {
    {P::Box, 2.9, -2.1, 7.2, 1.8, {8, 8, 10}},       {P::Box, 4.6, 0.1, 5.8, 10.8, {8, 8, 10}},
    {P::Box, 4.6, 0.1, 5.8, 0.05, {150, 152, 150}},  {P::Box, 4.6, 10.85, 5.8, 0.05, {150, 152, 150}},
    {P::Box, 4.6, 0.1, 0.05, 10.8, {150, 152, 150}}, {P::Box, 10.35, 0.1, 0.05, 10.8, {150, 152, 150}},
    {P::Box, 4.6, 5.47, 5.8, 0.06, {150, 152, 150}},
};
constexpr Lamp kSuperSports4Lamps[] = {
    {0, 8, L::Disc, 3.21, 7.72, 0.55, 0.55}, {1, 8, L::Disc, 3.21, 2.73, 0.55, 0.55},
    {7, 0, L::Disc, 5.22, 9.22, 0.55, 0.55}, {7, 1, L::Disc, 5.22, 8.22, 0.55, 0.55},
    {7, 2, L::Disc, 5.22, 7.22, 0.55, 0.55}, {7, 3, L::Disc, 5.22, 6.22, 0.55, 0.55},
    {7, 4, L::Disc, 5.22, 5.22, 0.55, 0.55}, {7, 5, L::Disc, 5.22, 4.22, 0.55, 0.55},
    {7, 6, L::Disc, 5.22, 3.23, 0.55, 0.55}, {7, 7, L::Disc, 5.22, 2.23, 0.55, 0.55},
    {7, 8, L::Disc, 5.22, 1.23, 0.55, 0.55}, {6, 0, L::Disc, 6.22, 9.22, 0.55, 0.55},
    {6, 1, L::Disc, 6.22, 8.22, 0.55, 0.55}, {6, 2, L::Disc, 6.22, 7.22, 0.55, 0.55},
    {6, 3, L::Disc, 6.22, 6.22, 0.55, 0.55}, {6, 4, L::Disc, 6.22, 5.22, 0.55, 0.55},
    {6, 5, L::Disc, 6.22, 4.22, 0.55, 0.55}, {6, 6, L::Disc, 6.22, 3.23, 0.55, 0.55},
    {6, 7, L::Disc, 6.22, 2.23, 0.55, 0.55}, {6, 8, L::Disc, 6.22, 1.23, 0.55, 0.55},
    {9, 8, L::Disc, 7.22, 9.97, 0.55, 0.55}, {5, 0, L::Disc, 7.22, 9.22, 0.55, 0.55},
    {5, 1, L::Disc, 7.22, 8.22, 0.55, 0.55}, {5, 2, L::Disc, 7.22, 7.22, 0.55, 0.55},
    {5, 3, L::Disc, 7.22, 6.22, 0.55, 0.55}, {5, 4, L::Disc, 7.22, 5.22, 0.55, 0.55},
    {5, 5, L::Disc, 7.22, 4.22, 0.55, 0.55}, {5, 6, L::Disc, 7.22, 3.23, 0.55, 0.55},
    {5, 7, L::Disc, 7.22, 2.23, 0.55, 0.55}, {5, 8, L::Disc, 7.22, 1.23, 0.55, 0.55},
    {8, 8, L::Disc, 7.22, 0.47, 0.55, 0.55}, {4, 0, L::Disc, 8.22, 9.22, 0.55, 0.55},
    {4, 1, L::Disc, 8.22, 8.22, 0.55, 0.55}, {4, 2, L::Disc, 8.22, 7.22, 0.55, 0.55},
    {4, 3, L::Disc, 8.22, 6.22, 0.55, 0.55}, {4, 4, L::Disc, 8.22, 5.22, 0.55, 0.55},
    {4, 5, L::Disc, 8.22, 4.22, 0.55, 0.55}, {4, 6, L::Disc, 8.22, 3.23, 0.55, 0.55},
    {4, 7, L::Disc, 8.22, 2.23, 0.55, 0.55}, {4, 8, L::Disc, 8.22, 1.23, 0.55, 0.55},
    {3, 0, L::Disc, 9.22, 9.22, 0.55, 0.55}, {3, 1, L::Disc, 9.22, 8.22, 0.55, 0.55},
    {3, 2, L::Disc, 9.22, 7.22, 0.55, 0.55}, {3, 3, L::Disc, 9.22, 6.22, 0.55, 0.55},
    {3, 4, L::Disc, 9.22, 5.22, 0.55, 0.55}, {3, 5, L::Disc, 9.22, 4.22, 0.55, 0.55},
    {3, 6, L::Disc, 9.22, 3.23, 0.55, 0.55}, {3, 7, L::Disc, 9.22, 2.23, 0.55, 0.55},
    {3, 8, L::Disc, 9.22, 1.23, 0.55, 0.55}, {9, 0, L::Digit, 3.6, -1.95, 1.1, 1.5},
    {8, 0, L::Digit, 4.7, -1.95, 1.1, 1.5},  {1, 0, L::Digit, 7.2, -1.95, 1.1, 1.5},
    {0, 0, L::Digit, 8.3, -1.95, 1.1, 1.5},
};
constexpr Scale kSuperSports4Scale{57.14, -61.4, 141.4};

Game::Outputs wire_super_sports_4(std::uint32_t r, std::uint32_t o) {
  const std::uint32_t switches = ((o >> 7) & 1) << (4 + ((r >> 5) & 1));
  return {r & 0x3FF, (o & 0xFF) | ((r << 6) & 0x100), (r & 3) | ((r >> 6) & 0x0C) | switches,
          binary_speaker(r & 0x400)};
}

TiGame make_super_sports_4() {
  TiGame made;
  Game& game = made.game;
  game.id = "ssports4";
  game.name = "Super Sports-4";
  game.maker = "U.S. Games";
  game.clock_hz = 350'000;
  game.cycles = kPeriods;
  game.grids = 10;
  game.share = 12;
  game.width = 620;
  game.height = 1090;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{28, 50, 104}, {"SUPER SPORTS-4", {310, 788}, 18}, kSuperSports4Scale, kSuperSports4Prints});
  };
  add_lamps(game.lights, kSuperSports4Lamps, kSuperSports4Scale);
  game.buttons = {
      key("P2 Kick/Up-Left", "Q, Pad2 A", 3, 1, 19, 810, 74.6, 42, "Kick", {198, 44, 38}, kWhite),
      key("P2 Info/Up-Right", "R, Pad2 X", 3, 2, 103.6, 810, 74.6, 42, "Info"),
      key("P1 Kick/Up-Left", "Space, Pad1 A", 2, 1, 357.3, 810, 74.6, 42, "Kick", {198, 44, 38}, kWhite),
      key("P1 Info/Up-Right", "N, Pad1 X", 2, 2, 441.9, 810, 74.6, 42, "Info"),
      key("P2 Pass", "E, Pad2 B", 3, 4, 19, 860, 74.6, 42, "Pass", {226, 190, 52}),
      key("P2 O.P.", "F, Pad2 Y", 3, 8, 103.6, 860, 74.6, 42, "O.P."),
      key("P1 Pass the Ball", "B, Pad1 B", 2, 4, 357.3, 860, 74.6, 42, "Pass", {226, 190, 52}),
      key("P1 O.P.", "M, Pad1 Y", 2, 8, 441.9, 860, 74.6, 42, "O.P."),
      key("P2 Up", "W, Pad2 Up, Pad2 LStickUp", 1, 2, 103.6, 910, 74.6, 42, "^"),
      key("P1 Up", "Up, Pad1 Up, Pad1 LStickUp", 0, 1, 441.9, 910, 74.6, 42, "^"),
      key("P2 Left", "A, Pad2 Left, Pad2 LStickLeft", 1, 8, 19, 960, 74.6, 42, "<"),
      key("P2 Right", "D, Pad2 Right, Pad2 LStickRight", 1, 4, 188.1, 960, 74.6, 42, ">"),
      key("P1 Left", "Left, Pad1 Left, Pad1 LStickLeft", 0, 4, 357.3, 960, 74.6, 42, "<"),
      key("P1 Right", "Right, Pad1 Right, Pad1 LStickRight", 0, 8, 526.4, 960, 74.6, 42, ">"),
      key("P2 Down", "S, Pad2 Down, Pad2 LStickDown", 1, 1, 103.6, 1010, 74.6, 42, "V"),
      key("P1 Down", "Down, Pad1 Down, Pad1 LStickDown", 0, 2, 441.9, 1010, 74.6, 42, "V"),
  };
  game.switches = {
      slide("Game Switch", "1, Pad1 Back", "Game",
            {{"Basketball", 4, 2}, {"Football", 4, 0}, {"Soccer", 4, 1}, {"Hockey", 4, 3}}, 120, 1068, 240, 16),
      slide("Speed Switch", "3, Pad1 LStick", "Speed", {{"Hi", 5, 4}, {"Lo", 5, 0}}, 400, 1068, 60, 16),
      slide("Players Dial", "P, Pad1 RStick", "Players", {{"1", 5, 8}, {"2", 5, 0}}, 500, 1068, 60, 16),
  };
  made.chip = Model::Tms1100;
  made.program = {"mp1219", 2048, "12a625a13bdb57b82b35c42b175d38756a1e2e04"};
  made.output_array = {"tms1100_ssports4_output.bin", 32, "3348edb697e996b5ab82be54076b9cd444e0f2b1"};
  made.wire = wire_super_sports_4;
  return made;
}

// ---- Space Cruiser and Strategy Football ----

constexpr Print kSpaceCruiserPrints[] = {
    {P::Box, 2.9, -2.1, 6.4, 1.8, {8, 8, 10}},         {P::Box, 4.8, -0.05, 4.4, 10.1, {8, 8, 10}},
    {P::Box, 4.8, -0.05, 4.4, 0.05, {150, 152, 150}},  {P::Box, 4.8, 10, 4.4, 0.05, {150, 152, 150}},
    {P::Box, 4.8, -0.05, 0.05, 10.1, {150, 152, 150}}, {P::Box, 9.15, -0.05, 0.05, 10.1, {150, 152, 150}},
    {P::Box, 4.8, 4.97, 4.4, 0.06, {150, 152, 150}},
};
constexpr Lamp kSpaceCruiserLamps[] = {
    {0, 8, L::Disc, 3.21, 7.22, 0.55, 0.55}, {3, 9, L::Disc, 3.21, 2.23, 0.55, 0.55},
    {7, 0, L::Disc, 5.22, 9.22, 0.55, 0.55}, {7, 1, L::Disc, 5.22, 8.22, 0.55, 0.55},
    {7, 2, L::Disc, 5.22, 7.22, 0.55, 0.55}, {7, 3, L::Disc, 5.22, 6.22, 0.55, 0.55},
    {7, 4, L::Disc, 5.22, 5.22, 0.55, 0.55}, {7, 5, L::Disc, 5.22, 4.22, 0.55, 0.55},
    {7, 6, L::Disc, 5.22, 3.23, 0.55, 0.55}, {7, 7, L::Disc, 5.22, 2.23, 0.55, 0.55},
    {7, 8, L::Disc, 5.22, 1.23, 0.55, 0.55}, {7, 9, L::Disc, 5.22, 0.22, 0.55, 0.55},
    {6, 0, L::Disc, 6.22, 9.22, 0.55, 0.55}, {6, 1, L::Disc, 6.22, 8.22, 0.55, 0.55},
    {6, 2, L::Disc, 6.22, 7.22, 0.55, 0.55}, {6, 3, L::Disc, 6.22, 6.22, 0.55, 0.55},
    {6, 4, L::Disc, 6.22, 5.22, 0.55, 0.55}, {6, 5, L::Disc, 6.22, 4.22, 0.55, 0.55},
    {6, 6, L::Disc, 6.22, 3.23, 0.55, 0.55}, {6, 7, L::Disc, 6.22, 2.23, 0.55, 0.55},
    {6, 8, L::Disc, 6.22, 1.23, 0.55, 0.55}, {6, 9, L::Disc, 6.22, 0.22, 0.55, 0.55},
    {5, 0, L::Disc, 7.22, 9.22, 0.55, 0.55}, {5, 1, L::Disc, 7.22, 8.22, 0.55, 0.55},
    {5, 2, L::Disc, 7.22, 7.22, 0.55, 0.55}, {5, 3, L::Disc, 7.22, 6.22, 0.55, 0.55},
    {5, 4, L::Disc, 7.22, 5.22, 0.55, 0.55}, {5, 5, L::Disc, 7.22, 4.22, 0.55, 0.55},
    {5, 6, L::Disc, 7.22, 3.23, 0.55, 0.55}, {5, 7, L::Disc, 7.22, 2.23, 0.55, 0.55},
    {5, 8, L::Disc, 7.22, 1.23, 0.55, 0.55}, {5, 9, L::Disc, 7.22, 0.22, 0.55, 0.55},
    {4, 0, L::Disc, 8.22, 9.22, 0.55, 0.55}, {4, 1, L::Disc, 8.22, 8.22, 0.55, 0.55},
    {4, 2, L::Disc, 8.22, 7.22, 0.55, 0.55}, {4, 3, L::Disc, 8.22, 6.22, 0.55, 0.55},
    {4, 4, L::Disc, 8.22, 5.22, 0.55, 0.55}, {4, 5, L::Disc, 8.22, 4.22, 0.55, 0.55},
    {4, 6, L::Disc, 8.22, 3.23, 0.55, 0.55}, {4, 7, L::Disc, 8.22, 2.23, 0.55, 0.55},
    {4, 8, L::Disc, 8.22, 1.23, 0.55, 0.55}, {4, 9, L::Disc, 8.22, 0.22, 0.55, 0.55},
    {0, 0, L::Digit, 3.2, -1.95, 1.1, 1.5},  {1, 0, L::Digit, 4.3, -1.95, 1.1, 1.5},
    {2, 0, L::Digit, 6.8, -1.95, 1.1, 1.5},  {3, 0, L::Digit, 7.9, -1.95, 1.1, 1.5},
};
constexpr Scale kSpaceCruiserScale{60.8, -54.8, 149.8};

Game::Outputs wire_space_cruiser(std::uint32_t r, std::uint32_t o) {
  const std::uint32_t switches = ((o >> 7) & 1) << (4 + ((r >> 7) & 1));
  return {r & 0xFF, (o & 0xFF) | (r & 0x300), (r & 0x0F) | switches, binary_speaker(r & 0x400)};
}

TiGame make_space_cruiser() {
  TiGame made;
  Game& game = made.game;
  game.id = "scruiser";
  game.name = "Space Cruiser and Strategy Football";
  game.maker = "U.S. Games";
  game.clock_hz = 350'000;
  game.cycles = kPeriods;
  game.grids = 8;
  game.share = 10;
  game.width = 620;
  game.height = 1090;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{60, 60, 66}, {"SPACE CRUISER", {310, 788}, 18}, kSpaceCruiserScale, kSpaceCruiserPrints});
  };
  add_lamps(game.lights, kSpaceCruiserLamps, kSpaceCruiserScale);
  game.buttons = {
      key("P2 Kick", "Q, Pad2 A", 2, 2, 19, 810, 74.6, 42, "Kick", {198, 44, 38}, kWhite),
      key("P2 Info", "R, Pad2 X", 2, 1, 103.6, 810, 74.6, 42, "Info"),
      key("P1 Kick", "Space, Pad1 A", 3, 2, 357.3, 810, 74.6, 42, "Kick", {198, 44, 38}, kWhite),
      key("P1 Info", "N, Pad1 X", 3, 1, 441.9, 810, 74.6, 42, "Info"),
      key("P2 Pass", "E, Pad2 B", 2, 8, 19, 860, 74.6, 42, "Pass", {226, 190, 52}),
      key("P2 QB/WB", "F, Pad2 Y", 2, 4, 103.6, 860, 74.6, 42, "QB/WB"),
      key("P1 Pass the Ball", "B, Pad1 B", 3, 8, 357.3, 860, 74.6, 42, "Pass", {226, 190, 52}),
      key("P1 QB/WB", "M, Pad1 Y", 3, 4, 441.9, 860, 74.6, 42, "QB/WB"),
      key("P2 Up", "W, Pad2 Up, Pad2 LStickUp", 0, 2, 103.6, 910, 74.6, 42, "^"),
      key("P1 Up", "Up, Pad1 Up, Pad1 LStickUp", 1, 1, 441.9, 910, 74.6, 42, "^"),
      key("P2 Left", "A, Pad2 Left, Pad2 LStickLeft", 0, 8, 19, 960, 74.6, 42, "<"),
      key("P2 Right", "D, Pad2 Right, Pad2 LStickRight", 0, 4, 188.1, 960, 74.6, 42, ">"),
      key("P1 Left", "Left, Pad1 Left, Pad1 LStickLeft", 1, 4, 357.3, 960, 74.6, 42, "<"),
      key("P1 Right", "Right, Pad1 Right, Pad1 LStickRight", 1, 8, 526.4, 960, 74.6, 42, ">"),
      key("P2 Down", "S, Pad2 Down, Pad2 LStickDown", 0, 1, 103.6, 1010, 74.6, 42, "V"),
      key("P1 Down", "Down, Pad1 Down, Pad1 LStickDown", 1, 2, 441.9, 1010, 74.6, 42, "V"),
  };
  game.switches = {
      slide("Game Switch", "1, Pad1 Back", "Game", {{"Space", 4, 2}, {"Football", 4, 0}}, 160, 1068, 140, 16),
      slide("Speed Switch", "3, Pad1 LStick", "Speed", {{"Slow", 5, 0}, {"Fast", 5, 8}}, 350, 1068, 80, 16),
      slide("Players Dial", "P, Pad1 RStick", "Players", {{"1", 5, 4}, {"2", 5, 0}}, 480, 1068, 60, 16),
  };
  made.chip = Model::Tms1100;
  made.program = {"mp1209", 2048, "52beb30d8a5e4c85433db5722024f4011a07345b"};
  made.output_array = {"tms1100_scruiser_output.bin", 32, "3348edb697e996b5ab82be54076b9cd444e0f2b1"};
  made.wire = wire_space_cruiser;
  return made;
}

// ---- Playmaker: Hockey, Soccer, Basketball ----

constexpr Print kPlaymakerPrints[] = {
    {P::Box, 13, -5.4, 14.5, 5, {8, 8, 10}},         {P::Box, 9.6, -0.4, 24.4, 37.8, {8, 8, 10}},
    {P::Box, 9.6, -0.4, 24.4, 0.2, {214, 214, 210}}, {P::Box, 9.6, 37.2, 24.4, 0.2, {214, 214, 210}},
    {P::Box, 9.6, -0.4, 0.2, 37.8, {214, 214, 210}}, {P::Box, 33.8, -0.4, 0.2, 37.8, {214, 214, 210}},
    {P::Box, 9.6, 18.4, 24.4, 0.2, {214, 214, 210}},
};
constexpr Lamp kPlaymakerLamps[] = {
    {7, 4, L::Disc, 11.95, 34.95, 1.1, 1.1}, {6, 4, L::Disc, 11.95, 29.95, 1.1, 1.1},
    {5, 4, L::Disc, 11.95, 24.95, 1.1, 1.1}, {4, 4, L::Disc, 11.95, 19.95, 1.1, 1.1},
    {3, 4, L::Disc, 11.95, 14.95, 1.1, 1.1}, {2, 4, L::Disc, 11.95, 9.95, 1.1, 1.1},
    {1, 4, L::Disc, 11.95, 4.95, 1.1, 1.1},  {0, 4, L::Disc, 11.95, -0.05, 1.1, 1.1},
    {7, 3, L::Disc, 16.95, 34.95, 1.1, 1.1}, {6, 3, L::Disc, 16.95, 29.95, 1.1, 1.1},
    {5, 3, L::Disc, 16.95, 24.95, 1.1, 1.1}, {4, 3, L::Disc, 16.95, 19.95, 1.1, 1.1},
    {3, 3, L::Disc, 16.95, 14.95, 1.1, 1.1}, {2, 3, L::Disc, 16.95, 9.95, 1.1, 1.1},
    {1, 3, L::Disc, 16.95, 4.95, 1.1, 1.1},  {0, 3, L::Disc, 16.95, -0.05, 1.1, 1.1},
    {7, 2, L::Disc, 21.95, 34.95, 1.1, 1.1}, {6, 2, L::Disc, 21.95, 29.95, 1.1, 1.1},
    {5, 2, L::Disc, 21.95, 24.95, 1.1, 1.1}, {4, 2, L::Disc, 21.95, 19.95, 1.1, 1.1},
    {3, 2, L::Disc, 21.95, 14.95, 1.1, 1.1}, {2, 2, L::Disc, 21.95, 9.95, 1.1, 1.1},
    {1, 2, L::Disc, 21.95, 4.95, 1.1, 1.1},  {0, 2, L::Disc, 21.95, -0.05, 1.1, 1.1},
    {7, 1, L::Disc, 26.95, 34.95, 1.1, 1.1}, {6, 1, L::Disc, 26.95, 29.95, 1.1, 1.1},
    {5, 1, L::Disc, 26.95, 24.95, 1.1, 1.1}, {4, 1, L::Disc, 26.95, 19.95, 1.1, 1.1},
    {3, 1, L::Disc, 26.95, 14.95, 1.1, 1.1}, {2, 1, L::Disc, 26.95, 9.95, 1.1, 1.1},
    {1, 1, L::Disc, 26.95, 4.95, 1.1, 1.1},  {0, 1, L::Disc, 26.95, -0.05, 1.1, 1.1},
    {7, 0, L::Disc, 31.95, 34.95, 1.1, 1.1}, {6, 0, L::Disc, 31.95, 29.95, 1.1, 1.1},
    {5, 0, L::Disc, 31.95, 24.95, 1.1, 1.1}, {4, 0, L::Disc, 31.95, 19.95, 1.1, 1.1},
    {3, 0, L::Disc, 31.95, 14.95, 1.1, 1.1}, {2, 0, L::Disc, 31.95, 9.95, 1.1, 1.1},
    {1, 0, L::Disc, 31.95, 4.95, 1.1, 1.1},  {0, 0, L::Disc, 31.95, -0.05, 1.1, 1.1},
    {9, 0, L::Digit, 15.7, -4.9, 4.4, 4},    {8, 0, L::Digit, 20.3, -4.9, 4.4, 4},
};
constexpr Scale kPlaymakerScale{16.59, -51.7, 109.5};

Game::Outputs wire_playmaker(std::uint32_t r, std::uint32_t o) {
  return {r & 0x3FF, o & 0x7F, r & 0x0F, binary_speaker(r & 0x400)};
}

TiGame make_playmaker() {
  TiGame made;
  Game& game = made.game;
  game.id = "playmaker";
  game.name = "Playmaker: Hockey, Soccer, Basketball";
  game.maker = "Tiger";
  game.clock_hz = 375'000;
  game.cycles = kPeriods;
  game.grids = 10;
  game.share = 12;
  game.width = 620;
  game.height = 1060;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{38, 38, 44}, {"PLAYMAKER", {310, 768}, 18}, kPlaymakerScale, kPlaymakerPrints});
  };
  add_lamps(game.lights, kPlaymakerLamps, kPlaymakerScale);
  game.buttons = {
      key("P2 Shoot", "Q, Pad2 A", 2, 1, 19, 800, 64, 62, "Shoot", {198, 44, 38}, kWhite),
      key("P2 Up", "W, Pad2 Up, Pad2 LStickUp", 1, 8, 167, 800, 64, 62, "^"),
      key("P1 Up", "Up, Pad1 Up, Pad1 LStickUp", 0, 8, 389, 800, 64, 62, "^"),
      key("P1 Shoot", "Space, Pad1 A", 2, 4, 537, 800, 64, 62, "Shoot", {198, 44, 38}, kWhite),
      key("P2 Pass", "E, Pad2 B", 2, 2, 19, 870, 64, 62, "Pass", {226, 190, 52}),
      key("P2 Left", "A, Pad2 Left, Pad2 LStickLeft", 1, 1, 93, 870, 64, 62, "<"),
      key("P2 Right", "D, Pad2 Right, Pad2 LStickRight", 1, 2, 241, 870, 64, 62, ">"),
      key("P1 Left", "Left, Pad1 Left, Pad1 LStickLeft", 0, 1, 315, 870, 64, 62, "<"),
      key("P1 Right", "Right, Pad1 Right, Pad1 LStickRight", 0, 2, 463, 870, 64, 62, ">"),
      key("P1 Pass the Ball", "B, Pad1 B", 2, 8, 537, 870, 64, 62, "Pass", {226, 190, 52}),
      key("P2 Down", "S, Pad2 Down, Pad2 LStickDown", 1, 4, 167, 940, 64, 62, "V"),
      key("P1 Down", "Down, Pad1 Down, Pad1 LStickDown", 0, 4, 389, 940, 64, 62, "V"),
  };
  game.switches = {
      slide("Cartridge", "4, Pad1 Back", "Card",
            {{"Basketball", 3, 1}, {"Soccer", 3, 2}, {"Hockey", 3, 3}, {"None", 3, 0}}, 190, 1030, 240, 16),
  };
  made.chip = Model::Tms1100;
  made.program = {"mp1215", 2048, "33f6e2b86fae2fd9e4b0a4b8dc842c257ca3047d"};
  made.output_array = {"tms1100_playmaker_output.pla", 365, "4a9af9f3d18af504145690cb0f6444ff1aef26ca"};
  made.wire = wire_playmaker;
  return made;
}

// ---- Deluxe Football with Instant Replay ----

constexpr Print kDeluxeFootballPrints[] = {
    {P::Box, 1.5, -4.4, 12.4, 3.8, {8, 8, 10}}, {P::Box, 0, 0, 15.4, 30.2, {36, 38, 36}},
    {P::Box, 0.2, 0.2, 15, 29.8, {0, 0, 0}},    {P::Box, 0, 3, 15.4, 0.2, {36, 38, 36}},
    {P::Box, 0, 6, 15.4, 0.2, {36, 38, 36}},    {P::Box, 0, 9, 15.4, 0.2, {36, 38, 36}},
    {P::Box, 0, 12, 15.4, 0.2, {36, 38, 36}},   {P::Box, 0, 15, 15.4, 0.2, {36, 38, 36}},
    {P::Box, 0, 18, 15.4, 0.2, {36, 38, 36}},   {P::Box, 0, 21, 15.4, 0.2, {36, 38, 36}},
    {P::Box, 0, 24, 15.4, 0.2, {36, 38, 36}},   {P::Box, 0, 27, 15.4, 0.2, {36, 38, 36}},
    {P::Box, 2.2, 1, 11, 13, {0, 0, 0}},        {P::Box, 2.2, 16, 11, 13, {0, 0, 0}},
};
constexpr Lamp kDeluxeFootballLamps[] = {
    {0, 0, L::Disc, 13.2, 1.6, 1, 1},       {1, 0, L::Disc, 13.2, 4.6, 1, 1},
    {2, 0, L::Disc, 13.2, 7.6, 1, 1},       {3, 0, L::Disc, 13.2, 10.6, 1, 1},
    {4, 0, L::Disc, 13.2, 13.6, 1, 1},      {5, 0, L::Disc, 13.2, 16.6, 1, 1},
    {6, 0, L::Disc, 13.2, 19.6, 1, 1},      {7, 0, L::Disc, 13.2, 22.6, 1, 1},
    {8, 0, L::Disc, 13.2, 25.6, 1, 1},      {9, 0, L::Disc, 13.2, 28.6, 1, 1},
    {0, 2, L::Disc, 9.2, 1.6, 1, 1},        {1, 2, L::Disc, 9.2, 4.6, 1, 1},
    {2, 2, L::Disc, 9.2, 7.6, 1, 1},        {3, 2, L::Disc, 9.2, 10.6, 1, 1},
    {4, 2, L::Disc, 9.2, 13.6, 1, 1},       {5, 2, L::Disc, 9.2, 16.6, 1, 1},
    {6, 2, L::Disc, 9.2, 19.6, 1, 1},       {7, 2, L::Disc, 9.2, 22.6, 1, 1},
    {8, 2, L::Disc, 9.2, 25.6, 1, 1},       {9, 2, L::Disc, 9.2, 28.6, 1, 1},
    {0, 4, L::Disc, 5.2, 1.6, 1, 1},        {1, 4, L::Disc, 5.2, 4.6, 1, 1},
    {2, 4, L::Disc, 5.2, 7.6, 1, 1},        {3, 4, L::Disc, 5.2, 10.6, 1, 1},
    {4, 4, L::Disc, 5.2, 13.6, 1, 1},       {5, 4, L::Disc, 5.2, 16.6, 1, 1},
    {6, 4, L::Disc, 5.2, 19.6, 1, 1},       {7, 4, L::Disc, 5.2, 22.6, 1, 1},
    {8, 4, L::Disc, 5.2, 25.6, 1, 1},       {9, 4, L::Disc, 5.2, 28.6, 1, 1},
    {0, 6, L::Disc, 1.2, 1.6, 1, 1},        {1, 6, L::Disc, 1.2, 4.6, 1, 1},
    {2, 6, L::Disc, 1.2, 7.6, 1, 1},        {3, 6, L::Disc, 1.2, 10.6, 1, 1},
    {4, 6, L::Disc, 1.2, 13.6, 1, 1},       {5, 6, L::Disc, 1.2, 16.6, 1, 1},
    {6, 6, L::Disc, 1.2, 19.6, 1, 1},       {7, 6, L::Disc, 1.2, 22.6, 1, 1},
    {8, 6, L::Disc, 1.2, 25.6, 1, 1},       {9, 6, L::Disc, 1.2, 28.6, 1, 1},
    {10, 0, L::Digit, 2.2, -4.1, 2.6, 3.2}, {11, 0, L::Digit, 4.8, -4.1, 2.6, 3.2},
    {12, 0, L::Digit, 8, -4.1, 2.6, 3.2},   {13, 0, L::Digit, 10.6, -4.1, 2.6, 3.2},
};
constexpr Lamp kDeluxeFootballOthers[] = {
    {0, 1, L::Disc, 13.2, 0.6, 1, 1},  {1, 1, L::Disc, 13.2, 3.6, 1, 1},  {2, 1, L::Disc, 13.2, 6.6, 1, 1},
    {3, 1, L::Disc, 13.2, 9.6, 1, 1},  {4, 1, L::Disc, 13.2, 12.6, 1, 1}, {5, 1, L::Disc, 13.2, 15.6, 1, 1},
    {6, 1, L::Disc, 13.2, 18.6, 1, 1}, {7, 1, L::Disc, 13.2, 21.6, 1, 1}, {8, 1, L::Disc, 13.2, 24.6, 1, 1},
    {9, 1, L::Disc, 13.2, 27.6, 1, 1}, {0, 3, L::Disc, 9.2, 0.6, 1, 1},   {1, 3, L::Disc, 9.2, 3.6, 1, 1},
    {2, 3, L::Disc, 9.2, 6.6, 1, 1},   {3, 3, L::Disc, 9.2, 9.6, 1, 1},   {4, 3, L::Disc, 9.2, 12.6, 1, 1},
    {5, 3, L::Disc, 9.2, 15.6, 1, 1},  {6, 3, L::Disc, 9.2, 18.6, 1, 1},  {7, 3, L::Disc, 9.2, 21.6, 1, 1},
    {8, 3, L::Disc, 9.2, 24.6, 1, 1},  {9, 3, L::Disc, 9.2, 27.6, 1, 1},  {0, 5, L::Disc, 5.2, 0.6, 1, 1},
    {1, 5, L::Disc, 5.2, 3.6, 1, 1},   {2, 5, L::Disc, 5.2, 6.6, 1, 1},   {3, 5, L::Disc, 5.2, 9.6, 1, 1},
    {4, 5, L::Disc, 5.2, 12.6, 1, 1},  {5, 5, L::Disc, 5.2, 15.6, 1, 1},  {6, 5, L::Disc, 5.2, 18.6, 1, 1},
    {7, 5, L::Disc, 5.2, 21.6, 1, 1},  {8, 5, L::Disc, 5.2, 24.6, 1, 1},  {9, 5, L::Disc, 5.2, 27.6, 1, 1},
    {0, 7, L::Disc, 1.2, 0.6, 1, 1},   {1, 7, L::Disc, 1.2, 3.6, 1, 1},   {2, 7, L::Disc, 1.2, 6.6, 1, 1},
    {3, 7, L::Disc, 1.2, 9.6, 1, 1},   {4, 7, L::Disc, 1.2, 12.6, 1, 1},  {5, 7, L::Disc, 1.2, 15.6, 1, 1},
    {6, 7, L::Disc, 1.2, 18.6, 1, 1},  {7, 7, L::Disc, 1.2, 21.6, 1, 1},  {8, 7, L::Disc, 1.2, 24.6, 1, 1},
    {9, 7, L::Disc, 1.2, 27.6, 1, 1},
};
constexpr Scale kDeluxeFootballScale{21.67, 143.2, 118.3};

Game::Outputs wire_deluxe_football(std::uint32_t r, std::uint32_t o) {
  const std::uint32_t lines = r & 0x7F;
  const std::uint32_t grids = ((r & 0x100) != 0 ? lines : 0) | ((r & 0x80) != 0 ? lines << 7 : 0);
  return {grids, o & 0xFF, (r >> 3) & 0x0F, two_pin_speaker((r & 0x200) != 0, (r & 0x400) != 0)};
}

TiGame make_deluxe_football() {
  TiGame made;
  Game& game = made.game;
  game.id = "dxfootb";
  game.name = "Deluxe Football with Instant Replay";
  game.maker = "Tiger";
  game.clock_hz = 425'000;
  game.cycles = kPeriods;
  game.grids = 14;
  game.share = 16;
  game.width = 620;
  game.height = 1080;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{200, 200, 204}, {}, kDeluxeFootballScale, kDeluxeFootballPrints});
  };
  add_lamps(game.lights, kDeluxeFootballLamps, kDeluxeFootballScale);
  add_lamps(game.lights, kDeluxeFootballOthers, kDeluxeFootballScale, {60, 240, 80});
  game.buttons = {
      key("P2 Pass", "E, Pad2 B", 1, 2, 19, 840, 64, 66, "Pass", {226, 190, 52}),
      key("P2 Up", "W, Pad2 Up, Pad2 LStickUp", 2, 8, 167, 840, 64, 66, "^"),
      key("P1 Up", "Up, Pad1 Up, Pad1 LStickUp", 3, 8, 389, 840, 64, 66, "^"),
      key("P1 Pass", "Space, Pad1 A", 1, 8, 537, 840, 64, 66, "Pass", {198, 44, 38}, kWhite),
      key("P2 Kick", "Q, Pad2 A", 1, 1, 19, 914, 64, 66, "Kick", {198, 44, 38}, kWhite),
      key("P2 Left", "A, Pad2 Left, Pad2 LStickLeft", 2, 1, 93, 914, 64, 66, "<"),
      key("P2 Right", "D, Pad2 Right, Pad2 LStickRight", 2, 2, 241, 914, 64, 66, ">"),
      key("P1 Left", "Left, Pad1 Left, Pad1 LStickLeft", 3, 1, 315, 914, 64, 66, "<"),
      key("P1 Right", "Right, Pad1 Right, Pad1 LStickRight", 3, 2, 463, 914, 64, 66, ">"),
      key("Kick", "K, Pad1 B", 1, 4, 537, 914, 64, 66, "Kick", {226, 190, 52}),
      key("Replay", "L, Pad1 LB", 0, 1, 19, 988, 64, 66, "Replay"),
      key("P2 Down", "S, Pad2 Down, Pad2 LStickDown", 2, 4, 167, 988, 64, 66, "V"),
      key("P1 Down", "Down, Pad1 Down, Pad1 LStickDown", 3, 4, 389, 988, 64, 66, "V"),
      key("P1 Score", "Tab, Pad1 Back", 0, 2, 537, 988, 64, 66, "Score"),
  };
  made.chip = Model::Tms1400;
  made.program = {"mp7302", 4096, "c1318fe5c8f2db021d7d1264fc70158944045fa3"};
  made.output_array = {"tms1400_dxfootb_output.pla", 557, "8030e6dcd3878b58668c98cff36d93b764e1d67f"};
  made.wire = wire_deluxe_football;
  return made;
}

// ---- Finger Bowl ----

constexpr Print kFingerBowlPrints[] = {
    {P::Disc, -5, -5, 110, 110, {209, 209, 209}},
    {P::Disc, 21, -5, 110, 110, {209, 209, 209}},
    {P::Box, 6.5, 50, 113, 46.5, {209, 209, 209}},
    {P::Box, 40.5, -20, 45, 50, {209, 209, 209}},
    {P::Box, 43, -17.5, 40, 20.5, {0, 0, 0}},
    {P::Text, 43, 0, 20, 1.75, {209, 209, 209}, "EVENT"},
    {P::Text, 53, -15.75, 20, 1.75, {209, 209, 209}, "SCORE"},
    {P::Text, 63, 0, 20, 1.75, {209, 209, 209}, "PLAYER"},
    {P::Disc, 7.5, 7.5, 85, 85, {0, 0, 0}},
    {P::Disc, 33.5, 7.5, 85, 85, {0, 0, 0}},
    {P::Box, 50, 7.5, 26, 85, {0, 0, 0}},
    {P::Disc, 11.5, 11.5, 77, 77, {209, 209, 209}},
    {P::Disc, 37.5, 11.5, 77, 77, {209, 209, 209}},
    {P::Box, 50, 11.5, 26, 77, {209, 209, 209}},
    {P::Disc, 12, 12, 76, 76, {0, 0, 0}},
    {P::Disc, 38, 12, 76, 76, {0, 0, 0}},
    {P::Box, 50, 12, 26, 76, {0, 0, 0}},
    {P::Disc, 16, 16, 68, 68, {209, 209, 209}},
    {P::Disc, 42, 16, 68, 68, {209, 209, 209}},
    {P::Box, 50, 16, 26, 68, {209, 209, 209}},
    {P::Disc, 16.5, 16.5, 67, 67, {0, 0, 0}},
    {P::Disc, 42.5, 16.5, 67, 67, {0, 0, 0}},
    {P::Box, 50, 16.5, 26, 67, {0, 0, 0}},
    {P::Disc, 20.5, 20.5, 59, 59, {209, 209, 209}},
    {P::Disc, 46.5, 20.5, 59, 59, {209, 209, 209}},
    {P::Box, 50, 20.5, 26, 59, {209, 209, 209}},
    {P::Disc, 21, 21, 58, 58, {0, 0, 0}},
    {P::Disc, 47, 21, 58, 58, {0, 0, 0}},
    {P::Box, 50, 21, 26, 58, {0, 0, 0}},
    {P::Disc, 25, 25, 50, 50, {209, 209, 209}},
    {P::Disc, 51, 25, 50, 50, {209, 209, 209}},
    {P::Box, 50, 25, 26, 50, {209, 209, 209}},
    {P::Disc, 25.5, 25.5, 49, 49, {0, 0, 0}},
    {P::Disc, 51.5, 25.5, 49, 49, {0, 0, 0}},
    {P::Box, 50, 25.5, 26, 49, {0, 0, 0}},
    {P::Disc, 29.5, 29.5, 41, 41, {209, 209, 209}},
    {P::Disc, 55.5, 29.5, 41, 41, {209, 209, 209}},
    {P::Box, 50, 29.5, 26, 41, {209, 209, 209}},
    {P::Box, 41.75, 64, 1, 30, {209, 209, 209}},
    {P::Disc, 30.5, 30.5, 39, 39, {204, 89, 26}},
    {P::Disc, 56.5, 30.5, 39, 39, {204, 89, 26}},
    {P::Box, 50, 30.5, 26, 39, {204, 89, 26}},
    {P::Box, 18.5, 33, 2, 1, {209, 209, 209}},
    {P::Box, 21.5, 33, 2, 1, {209, 209, 209}},
    {P::Box, 24.5, 33, 2, 1, {209, 209, 209}},
    {P::Box, 27.5, 33, 2, 1, {209, 209, 209}},
    {P::Box, 30.5, 33, 2, 1, {209, 209, 209}},
    {P::Box, 33.5, 33, 2, 1, {209, 209, 209}},
    {P::Box, 36.5, 33, 2, 1, {209, 209, 209}},
    {P::Box, 39.5, 33, 2, 1, {209, 209, 209}},
    {P::Box, 42.5, 33, 2, 1, {209, 209, 209}},
    {P::Box, 45.5, 33, 2, 1, {209, 209, 209}},
    {P::Box, 48.5, 33, 2, 1, {209, 209, 209}},
    {P::Box, 51.5, 33, 2, 1, {209, 209, 209}},
    {P::Box, 54.5, 33, 2, 1, {209, 209, 209}},
    {P::Box, 57.5, 33, 2, 1, {209, 209, 209}},
    {P::Box, 60.5, 33, 2, 1, {209, 209, 209}},
    {P::Box, 63.5, 33, 2, 1, {209, 209, 209}},
    {P::Box, 66.5, 33, 2, 1, {209, 209, 209}},
    {P::Box, 69.5, 33, 2, 1, {209, 209, 209}},
    {P::Box, 72.5, 33, 2, 1, {209, 209, 209}},
    {P::Box, 75.5, 33, 2, 1, {209, 209, 209}},
    {P::Box, 78.5, 33, 2, 1, {209, 209, 209}},
    {P::Box, 81.5, 33, 2, 1, {209, 209, 209}},
    {P::Box, 84.5, 33, 2, 1, {209, 209, 209}},
    {P::Box, 87.5, 33, 2, 1, {209, 209, 209}},
    {P::Box, 90.5, 33, 2, 1, {209, 209, 209}},
    {P::Box, 93.5, 33, 2, 1, {209, 209, 209}},
    {P::Box, 96.5, 33, 2, 1, {209, 209, 209}},
    {P::Box, 99.5, 33, 2, 1, {209, 209, 209}},
    {P::Box, 102.5, 33, 2, 1, {209, 209, 209}},
    {P::Box, 105.5, 33, 2, 1, {209, 209, 209}},
    {P::Box, 30, 49.5, 66, 1, {209, 209, 209}},
    {P::Box, 30.25, 45.5, 65.5, 1, {209, 209, 209}},
    {P::Text, 31.75, 51, 3, 3, {5, 120, 184}, "1"},
    {P::Text, 35.75, 51.25, 6.5, 1.75, {5, 120, 184}, "MILE RUN"},
    {P::Text, 43, 51.75, 18.5, 1.25, {5, 120, 184}, "SLIDE OVER ALL NUMBERS, 1 FINGER."},
    {P::Text, 34.5, 54.75, 3, 3, {5, 120, 184}, "2"},
    {P::Text, 38.5, 53.92, 6.25, 1.75, {5, 120, 184}, "HURDLES"},
    {P::Text, 46, 54.42, 15.5, 1.25, {5, 120, 184}, "PLACE HURDLES BETWEEN ANY"},
    {P::Text, 40, 55.67, 21.5, 1.25, {5, 120, 184}, "NUMBERS - JUMP OVER - RECORD HURDLES"},
    {P::Text, 41.5, 56.92, 10, 1.25, {5, 120, 184}, "DOWN OR CLEARED."},
    {P::Text, 37, 59.5, 3, 3, {5, 120, 184}, "3"},
    {P::Text, 41, 59.58, 4.75, 1.75, {5, 120, 184}, "RELAYS"},
    {P::Text, 47, 60.08, 14.5, 1.25, {5, 120, 184}, "SLIDE OVER ALL NUMBERS - 2"},
    {P::Text, 41.5, 61.33, 20, 1.25, {5, 120, 184}, "HANDS, 1 HAND PER LAP - 2 LAPS TOTAL."},
    {P::Disc, 40, 63.38, 3.5, 3.5, {51, 178, 89}},
    {P::Text, 44, 63.5, 5, 1.75, {5, 120, 184}, "DISCUS"},
    {P::Text, 49.75, 64, 11.75, 1.25, {5, 120, 184}, "WIND UP AT 13, 14, 15 -"},
    {P::Text, 47, 65.25, 14.5, 1.25, {5, 120, 184}, "WHEN SIGNALED START AT 1,"},
    {P::Text, 48, 66.5, 13.5, 1.25, {5, 120, 184}, "SLIDE TILL TONE IS HEARD."},
    {P::Text, 62.5, 51, 3, 3, {5, 120, 184}, "5"},
    {P::Text, 66.5, 51.25, 10, 1.75, {5, 120, 184}, "WALKING RACE"},
    {P::Text, 77.75, 51.75, 15, 1.25, {5, 120, 184}, "HAND OVER HAND TOUCH ALL"},
    {P::Text, 66.5, 53, 25, 1.25, {5, 120, 184}, "NUMBERS. (1 FINGER MUST TOUCH AT ALL TIMES.)"},
    {P::Text, 62.5, 55, 3, 3, {5, 120, 184}, "6"},
    {P::Text, 66.5, 54.5, 10, 1.75, {5, 120, 184}, "HOP SKIP JUMP"},
    {P::Text, 77.75, 55, 14, 1.25, {5, 120, 184}, "SKIP AND JUMP NUMBERS -"},
    {P::Text, 66.5, 56.25, 24, 1.25, {5, 120, 184}, "EXAMPLE: TOUCH 1, 2, 4, 7, 8, 10, 13, 14... ETC."},
    {P::Text, 66.5, 57.5, 14.5, 1.25, {5, 120, 184}, "TWICE AROUND THE TRACK."},
    {P::Text, 62.5, 59.75, 3, 3, {5, 120, 184}, "7"},
    {P::Text, 66.5, 59, 8, 1.75, {5, 120, 184}, "POLE VAULT"},
    {P::Text, 75.5, 59.5, 11.5, 1.25, {5, 120, 184}, "STACK HURDLES OVER"},
    {P::Text, 66.5, 60.75, 20.5, 1.25, {5, 120, 184}, "NUMBER 10 - TOUCH NUMBERS 1 THRU 9"},
    {P::Text, 66.5, 62, 20, 1.25, {5, 120, 184}, "- JUMP OVER POLE - TOUCH NUMBER 11"},
    {P::Text, 66.5, 63.25, 17, 1.25, {5, 120, 184}, "- RECORD IF CLEARED OR MISSED."},
    {P::Disc, 62.25, 64.25, 3.5, 3.5, {209, 209, 209}},
    {P::Text, 66.5, 64.75, 7.5, 1.75, {5, 120, 184}, "LONG JUMP"},
    {P::Text, 75.5, 65.25, 6.5, 1.25, {5, 120, 184}, "SLIDE OVER"},
    {P::Text, 66.5, 66.5, 17, 1.25, {5, 120, 184}, "NUMBERS 1 THRU 7 - JUMP TO 13."},
    {P::Text, 42.17, 71.62, 10, 1.25, {209, 209, 209}, "ALL SET"},
    {P::Box, 39.88, 76, 1.25, 8.5, {0, 0, 0}},
    {P::Text, 58, 71.88, 10, 1.25, {209, 209, 209}, "START EVENT"},
    {P::Text, 73.83, 71.12, 10, 1.25, {209, 209, 209}, "PRACTICE"},
    {P::Text, 73.83, 72.38, 10, 1.25, {209, 209, 209}, "START"},
    {P::Text, 102.5, 70.88, 10, 1.25, {204, 89, 26}, "POLE VAULT"},
    {P::Text, 102.5, 72.12, 10, 1.25, {204, 89, 26}, "CLEARED"},
    {P::Text, 83.67, 29.38, 10, 1.25, {0, 0, 0}, "3 HURDLES"},
    {P::Text, 83.67, 30.62, 10, 1.25, {209, 209, 209}, "DOWN"},
    {P::Text, 87.67, 17.38, 10, 1.25, {204, 89, 26}, "POLE VAULT"},
    {P::Text, 87.67, 18.62, 10, 1.25, {204, 89, 26}, "MISSED"},
    {P::Box, 61.5, 8, 3, 3, {204, 89, 26}},
    {P::Box, 61.5, 26, 3, 3, {204, 89, 26}},
    {P::Text, 51, 26.88, 10, 1.25, {204, 89, 26}, "POLE"},
    {P::Text, 65, 26.88, 10, 1.25, {204, 89, 26}, "VAULT"},
    {P::Text, 42.17, 26.38, 10, 1.25, {209, 209, 209}, "LAST"},
    {P::Text, 42.17, 27.62, 10, 1.25, {209, 209, 209}, "SCORE"},
    {P::Text, 32.33, 29.38, 10, 1.25, {0, 0, 0}, "TOTAL"},
    {P::Text, 32.33, 30.62, 10, 1.25, {209, 209, 209}, "SCORE"},
    {P::Text, 32.33, 67.88, 10, 1.25, {209, 209, 209}, "PLAYER"},
    {P::Text, 32.33, 69.12, 10, 1.25, {209, 209, 209}, "NO."},
    {P::Disc, 43.67, 81.75, 7, 7, {204, 89, 26}},
    {P::Text, 44.67, 82.75, 5, 5, {0, 0, 0}, "1"},
    {P::Disc, 59.5, 77.5, 7, 7, {204, 89, 26}},
    {P::Text, 60.5, 78.5, 5, 5, {0, 0, 0}, "2"},
    {P::Disc, 75.33, 81.75, 7, 7, {204, 89, 26}},
    {P::Text, 76.33, 82.75, 5, 5, {0, 0, 0}, "3"},
    {P::Disc, 89.17, 72.25, 7, 7, {204, 89, 26}},
    {P::Text, 90.16, 73.25, 5, 5, {0, 0, 0}, "4"},
    {P::Disc, 104, 63, 7, 7, {204, 89, 26}},
    {P::Text, 105, 64, 5, 5, {0, 0, 0}, "5"},
    {P::Disc, 104, 46.5, 7, 7, {204, 89, 26}},
    {P::Text, 105, 47.5, 5, 5, {0, 0, 0}, "6"},
    {P::Disc, 104, 30, 7, 7, {209, 209, 209}},
    {P::Disc, 104.75, 30.75, 5.5, 5.5, {204, 89, 26}},
    {P::Text, 105, 31, 5, 5, {0, 0, 0}, "7"},
    {P::Disc, 89.17, 20.75, 7, 7, {204, 89, 26}},
    {P::Text, 90.16, 21.75, 5, 5, {0, 0, 0}, "8"},
    {P::Disc, 75.33, 11.25, 7, 7, {204, 89, 26}},
    {P::Text, 76.33, 12.25, 5, 5, {0, 0, 0}, "9"},
    {P::Disc, 59.5, 15.5, 7, 7, {204, 89, 26}},
    {P::Text, 60.5, 16.5, 5, 5, {0, 0, 0}, "10"},
    {P::Disc, 43.67, 11.25, 7, 7, {204, 89, 26}},
    {P::Text, 44.67, 12.25, 5, 5, {0, 0, 0}, "11"},
    {P::Disc, 29.83, 20.75, 7, 7, {204, 89, 26}},
    {P::Text, 30.83, 21.75, 5, 5, {0, 0, 0}, "12"},
    {P::Disc, 15, 30, 7, 7, {209, 209, 209}},
    {P::Disc, 15.75, 30.75, 5.5, 5.5, {51, 178, 89}},
    {P::Text, 16, 31, 5, 5, {0, 0, 0}, "13"},
    {P::Disc, 15, 46.5, 7, 7, {51, 178, 89}},
    {P::Text, 16, 47.5, 5, 5, {0, 0, 0}, "14"},
    {P::Disc, 15, 63, 7, 7, {51, 178, 89}},
    {P::Text, 16, 64, 5, 5, {0, 0, 0}, "15"},
    {P::Disc, 29.83, 72.25, 7, 7, {204, 89, 26}},
    {P::Text, 30.83, 73.25, 5, 5, {0, 0, 0}, "16"},
};
constexpr Lamp kFingerBowlLamps[] = {
    {0, 0, L::Digit, 49, -12.5, 8, 11},
    {1, 0, L::Digit, 59, -12.5, 8, 11},
    {2, 0, L::Digit, 69, -12.5, 8, 11},
};
constexpr Scale kFingerBowlScale{5.71, 40.5, 126.4};

Game::Outputs wire_finger_bowl(std::uint32_t r, std::uint32_t o) {
  return {r & 7, o & 0x7F, (r >> 4) & 0x0F, binary_speaker(r & 0x100)};
}

TiGame make_finger_bowl() {
  TiGame made;
  Game& game = made.game;
  game.id = "fingbowl";
  game.name = "Finger Bowl";
  game.maker = "Tiger";
  game.clock_hz = 250'000;
  game.cycles = kPeriods;
  game.grids = 3;
  game.share = 5;
  game.width = 800;
  game.height = 740;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) { draw_face(surface, {{44, 46, 52}, {}, kFingerBowlScale, kFingerBowlPrints}); };
  add_lamps(game.lights, kFingerBowlLamps, kFingerBowlScale);
  game.buttons = {
      round_key("Track 1", "1, Pad1 A", 0, 8, 278.3, 581.5, 62.8, "1", {200, 96, 40}),
      round_key("Track 2", "2, Pad1 B", 0, 4, 368.6, 557.2, 62.8, "2", {200, 96, 40}),
      round_key("Track 3", "3, Pad1 X", 0, 2, 458.9, 581.5, 62.8, "3", {200, 96, 40}),
      round_key("Track 4", "4, Pad1 Y", 0, 1, 537.9, 527.2, 62.8, "4", {200, 96, 40}),
      round_key("Track 5", "5, Pad1 LB", 1, 8, 622.5, 474.5, 62.8, "5", {200, 96, 40}),
      round_key("Track 6", "6, Pad1 RB", 1, 4, 622.5, 380.3, 62.8, "6", {200, 96, 40}),
      round_key("Track 7", "7, Pad1 LT", 1, 2, 622.5, 286.2, 62.8, "7", {200, 96, 40}),
      round_key("Track 8", "8, Pad1 RT", 1, 1, 537.9, 233.4, 62.8, "8", {200, 96, 40}),
      round_key("Track 9", "Q, Pad1 Up", 2, 8, 458.9, 179.2, 62.8, "9", {200, 96, 40}),
      round_key("Track 10", "W, Pad1 Right", 2, 4, 368.6, 203.4, 62.8, "10", {200, 96, 40}),
      round_key("Track 11", "E, Pad1 Down", 2, 2, 278.3, 179.2, 62.8, "11", {200, 96, 40}),
      round_key("Track 12", "R, Pad1 Left", 2, 1, 199.3, 233.4, 62.8, "12", {200, 96, 40}),
      round_key("Track 13", "T, Pad1 Back", 3, 8, 114.7, 286.2, 62.8, "13", {200, 96, 40}),
      round_key("Track 14", "Y, Pad1 Start", 3, 4, 114.7, 380.3, 62.8, "14", {200, 96, 40}),
      round_key("Track 15", "U, Pad1 LStick", 3, 2, 114.7, 474.5, 62.8, "15", {200, 96, 40}),
      round_key("Track 16", "I, Pad1 RStick", 3, 1, 199.3, 527.2, 62.8, "16", {200, 96, 40}),
  };
  made.chip = Model::Tms1100;
  made.program = {"mp1288", 2048, "65efe9fb25f6a5e0a1319558388d84053e003e93"};
  made.output_array = {"tms1100_fingbowl_output.bin", 32, "777c06c1ebb7884a268385b0f9d6d064400ff757"};
  made.wire = wire_finger_bowl;
  return made;
}

// ---- 7 in 1 Sports Stadium ----

constexpr Print kSevenInOnePrints[] = {
    {P::Box, 1, -3.3, 10.5, 2.6, {8, 8, 10}},         {P::Box, -0.4, 1.4, 13.4, 19.4, {8, 8, 10}},
    {P::Box, -0.4, 1.4, 13.4, 0.08, {214, 214, 210}}, {P::Box, -0.4, 20.72, 13.4, 0.08, {214, 214, 210}},
    {P::Box, -0.4, 1.4, 0.08, 19.4, {214, 214, 210}}, {P::Box, 12.92, 1.4, 0.08, 19.4, {214, 214, 210}},
};
constexpr Lamp kSevenInOneLamps[] = {
    {4, 0, L::Disc, 0.04, 1.54, 0.68, 0.68},   {5, 0, L::Disc, 3.04, 1.54, 0.68, 0.68},
    {6, 0, L::Disc, 6.04, 1.54, 0.68, 0.68},   {7, 0, L::Disc, 9.04, 1.54, 0.68, 0.68},
    {8, 0, L::Disc, 12.04, 1.54, 0.68, 0.68},  {4, 1, L::Disc, 0.04, 4.54, 0.68, 0.68},
    {5, 1, L::Disc, 3.04, 4.54, 0.68, 0.68},   {6, 1, L::Disc, 6.04, 4.54, 0.68, 0.68},
    {7, 1, L::Disc, 9.04, 4.54, 0.68, 0.68},   {8, 1, L::Disc, 12.04, 4.54, 0.68, 0.68},
    {4, 2, L::Disc, 0.04, 7.54, 0.68, 0.68},   {5, 2, L::Disc, 3.04, 7.54, 0.68, 0.68},
    {6, 2, L::Disc, 6.04, 7.54, 0.68, 0.68},   {7, 2, L::Disc, 9.04, 7.54, 0.68, 0.68},
    {8, 2, L::Disc, 12.04, 7.54, 0.68, 0.68},  {4, 3, L::Disc, 0.04, 10.54, 0.68, 0.68},
    {5, 3, L::Disc, 3.04, 10.54, 0.68, 0.68},  {6, 3, L::Disc, 6.04, 10.54, 0.68, 0.68},
    {7, 3, L::Disc, 9.04, 10.54, 0.68, 0.68},  {8, 3, L::Disc, 12.04, 10.54, 0.68, 0.68},
    {4, 4, L::Disc, 0.04, 13.54, 0.68, 0.68},  {5, 4, L::Disc, 3.04, 13.54, 0.68, 0.68},
    {6, 4, L::Disc, 6.04, 13.54, 0.68, 0.68},  {7, 4, L::Disc, 9.04, 13.54, 0.68, 0.68},
    {8, 4, L::Disc, 12.04, 13.54, 0.68, 0.68}, {4, 5, L::Disc, 0.04, 16.54, 0.68, 0.68},
    {5, 5, L::Disc, 3.04, 16.54, 0.68, 0.68},  {6, 5, L::Disc, 6.04, 16.54, 0.68, 0.68},
    {7, 5, L::Disc, 9.04, 16.54, 0.68, 0.68},  {8, 5, L::Disc, 12.04, 16.54, 0.68, 0.68},
    {4, 6, L::Disc, 0.04, 19.54, 0.68, 0.68},  {5, 6, L::Disc, 3.04, 19.54, 0.68, 0.68},
    {6, 6, L::Disc, 6.04, 19.54, 0.68, 0.68},  {7, 6, L::Disc, 9.04, 19.54, 0.68, 0.68},
    {8, 6, L::Disc, 12.04, 19.54, 0.68, 0.68}, {7, 7, L::Disc, 6.04, 15.04, 0.68, 0.68},
    {6, 7, L::Disc, 6.04, 18.04, 0.68, 0.68},  {5, 7, L::Disc, 4.54, 18.79, 0.68, 0.68},
    {4, 7, L::Disc, 7.54, 18.79, 0.68, 0.68},  {3, 0, L::Digit, 2, -3.1, 1.7, 2.2},
    {2, 0, L::Digit, 3.7, -3.1, 1.7, 2.2},     {1, 0, L::Digit, 7, -3.1, 1.7, 2.2},
    {0, 0, L::Digit, 8.7, -3.1, 1.7, 2.2},
};
constexpr Scale kSevenInOneScale{30.29, 120.7, 119};

Game::Outputs wire_seven_in_one(std::uint32_t r, std::uint32_t o) {
  return {r & 0x1FF, o & 0xFF, (r & 7) | ((r >> 7) & 8), binary_speaker(r & 0x200)};
}

TiGame make_seven_in_one() {
  TiGame made;
  Game& game = made.game;
  game.id = "t7in1ss";
  game.name = "7 in 1 Sports Stadium";
  game.maker = "Tiger";
  game.clock_hz = 425'000;
  game.cycles = kPeriods;
  game.grids = 9;
  game.share = 11;
  game.width = 620;
  game.height = 1070;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{36, 64, 120}, {"7 IN 1 SPORTS STADIUM", {310, 776}, 16}, kSevenInOneScale, kSevenInOnePrints});
  };
  add_lamps(game.lights, kSevenInOneLamps, kSevenInOneScale);
  game.buttons = {
      key("P2 Button 1", "Q, Pad2 A", 1, 1, 19, 800, 64, 62, "1", {198, 44, 38}, kWhite),
      key("P2 Up", "W, Pad2 Up, Pad2 LStickUp", 0, 2, 167, 800, 64, 62, "^"),
      key("P1 Up", "Up, Pad1 Up, Pad1 LStickUp", 2, 1, 389, 800, 64, 62, "^"),
      key("P1 Button 1", "Space, Pad1 A", 1, 2, 537, 800, 64, 62, "1", {198, 44, 38}, kWhite),
      key("P2 Button 2", "E, Pad2 B", 1, 4, 19, 870, 64, 62, "2", {226, 190, 52}),
      key("P2 Left", "A, Pad2 Left, Pad2 LStickLeft", 0, 8, 93, 870, 64, 62, "<"),
      key("P2 Right", "D, Pad2 Right, Pad2 LStickRight", 0, 4, 241, 870, 64, 62, ">"),
      key("P1 Left", "Left, Pad1 Left, Pad1 LStickLeft", 2, 4, 315, 870, 64, 62, "<"),
      key("P1 Right", "Right, Pad1 Right, Pad1 LStickRight", 2, 8, 463, 870, 64, 62, ">"),
      key("P1 Button 2", "N, Pad1 B", 1, 8, 537, 870, 64, 62, "2", {226, 190, 52}),
      key("P2 Down", "S, Pad2 Down, Pad2 LStickDown", 0, 1, 167, 940, 64, 62, "V"),
      key("P1 Down", "Down, Pad1 Down, Pad1 LStickDown", 2, 2, 389, 940, 64, 62, "V"),
  };
  game.switches = {
      slide("Players Switch", "3, Pad1 Back", "Players", {{"1", 3, 0}, {"2", 3, 1}}, 275, 1034, 70, 16),
  };
  made.chip = Model::Tms1400;
  made.program = {"mp7304", 4096, "fa10e60686af6828a61f05046abc3854ab49af95"};
  made.output_array = {"tms1400_t7in1ss_output.pla", 557, "bb7d58fa04e7606ccdf5b209e1b089948bdd1e7c"};
  made.tied_output = 0x400;
  made.tied_input = 0xC;
  made.wire = wire_seven_in_one;
  return made;
}

// ---- Basketball 2 ----

constexpr Print kBasketball2Prints[] = {
    {P::Box, 20.5, 14.9, 13.2, 2.6, {8, 8, 10}},
    {P::Box, 19, 18, 16.4, 30, {0, 0, 0}},
    {P::Box, 19.3, 19.3, 15.4, 27.4, {178, 178, 178}},
    {P::Box, 19.5, 19.5, 15, 27, {18, 0, 3}},
    {P::Box, 25.3, 18, 3.4, 30, {178, 178, 178}},
    {P::Box, 25.5, 19.5, 3, 27, {18, 0, 3}},
    {P::Box, 25, 26.05, 4, 13.8, {18, 0, 3}},
    {P::Disc, 25.3, 31.3, 3.4, 3.4, {178, 178, 178}},
    {P::Disc, 25.5, 31.5, 3, 3, {18, 0, 3}},
    {P::Box, 19, 32.9, 16.1, 0.2, {178, 178, 178}},
    {P::Disc, 25.3, 24.3, 3.4, 3.4, {178, 178, 178}},
    {P::Disc, 25.5, 24.5, 3, 3, {18, 0, 3}},
    {P::Box, 25.5, 23.9, 3, 2, {18, 0, 3}},
    {P::Box, 25.4, 25.8, 3.2, 0.2, {178, 178, 178}},
    {P::Disc, 25.3, 38.3, 3.4, 3.4, {178, 178, 178}},
    {P::Disc, 25.5, 38.5, 3, 3, {18, 0, 3}},
    {P::Box, 25.5, 40.1, 3, 2, {18, 0, 3}},
    {P::Box, 25.4, 40, 3.2, 0.2, {178, 178, 178}},
    {P::Box, 26.1, 18.5, 1.8, 1.8, {178, 178, 178}},
    {P::Box, 26.3, 18.7, 1.4, 1.4, {18, 0, 3}},
    {P::Box, 26.1, 45.7, 1.8, 1.8, {178, 178, 178}},
    {P::Box, 26.3, 45.9, 1.4, 1.4, {18, 0, 3}},
};
constexpr Lamp kBasketball2Lamps[] = {
    {4, 0, L::Disc, 20, 20, 1, 1},          {4, 1, L::Disc, 23.3, 21.5, 1, 1},
    {4, 2, L::Disc, 26.5, 21, 1, 1},        {4, 3, L::Disc, 29.7, 21.5, 1, 1},
    {6, 5, L::Disc, 33, 20, 1, 1},          {5, 0, L::Disc, 20, 25, 1, 1},
    {5, 1, L::Disc, 23.8, 24.5, 1, 1},      {5, 2, L::Disc, 26.5, 26.2, 1, 1},
    {5, 3, L::Disc, 29.2, 24.5, 1, 1},      {7, 4, L::Disc, 33, 25, 1, 1},
    {6, 0, L::Disc, 20, 30, 1, 1},          {6, 1, L::Disc, 23.3, 29, 1, 1},
    {6, 2, L::Disc, 26.5, 30, 1, 1},        {6, 3, L::Disc, 29.7, 29, 1, 1},
    {7, 5, L::Disc, 33, 30, 1, 1},          {7, 0, L::Disc, 20, 35, 1, 1},
    {7, 1, L::Disc, 23.3, 36, 1, 1},        {7, 2, L::Disc, 26.5, 35, 1, 1},
    {7, 3, L::Disc, 29.7, 36, 1, 1},        {8, 4, L::Disc, 33, 35, 1, 1},
    {8, 0, L::Disc, 20, 40, 1, 1},          {8, 1, L::Disc, 23.8, 40.5, 1, 1},
    {8, 2, L::Disc, 26.5, 38.8, 1, 1},      {8, 3, L::Disc, 29.2, 40.5, 1, 1},
    {8, 5, L::Disc, 33, 40, 1, 1},          {9, 0, L::Disc, 20, 45, 1, 1},
    {9, 1, L::Disc, 23.3, 43.5, 1, 1},      {9, 2, L::Disc, 26.5, 44, 1, 1},
    {9, 3, L::Disc, 29.7, 43.5, 1, 1},      {9, 5, L::Disc, 33, 45, 1, 1},
    {6, 4, L::Disc, 26.5, 18.9, 1, 1},      {9, 4, L::Disc, 26.5, 46.1, 1, 1},
    {0, 0, L::Digit, 21.2, 15.1, 1.8, 2.2}, {1, 0, L::Digit, 23, 15.1, 1.8, 2.2},
    {2, 0, L::Digit, 29.4, 15.1, 1.8, 2.2}, {3, 0, L::Digit, 31.2, 15.1, 1.8, 2.2},
};
constexpr Scale kBasketball2Scale{23.74, -365.7, -336.6};

Game::Outputs wire_basketball_2(std::uint32_t r, std::uint32_t o) {
  return {r & 0x3FF, o & 0x7F, (r >> 6) & 0x0F, binary_speaker(r & 0x400)};
}

TiGame make_basketball_2() {
  TiGame made;
  Game& game = made.game;
  game.id = "ebaskb2";
  game.name = "Basketball 2";
  game.maker = "Entex";
  game.clock_hz = 360'000;
  game.cycles = kPeriods;
  game.grids = 10;
  game.share = 12;
  game.width = 560;
  game.height = 1110;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{96, 28, 30}, {"BASKETBALL 2", {280, 826}, 18}, kBasketball2Scale, kBasketball2Prints});
  };
  add_lamps(game.lights, kBasketball2Lamps, kBasketball2Scale);
  game.buttons = {
      key("P2 Shoot", "Q, Pad2 A", 0, 4, 19, 850, 56.5, 62, "Shoot", {198, 44, 38}, kWhite),
      key("P2 Up", "W, Pad2 Up, Pad2 LStickUp", 2, 4, 152, 850, 56.5, 62, "^"),
      key("P1 Up", "Up, Pad1 Up, Pad1 LStickUp", 3, 4, 351.5, 850, 56.5, 62, "^"),
      key("P1 Shoot", "Space, Pad1 A", 1, 8, 484.5, 850, 56.5, 62, "Shoot", {198, 44, 38}, kWhite),
      key("P2 Pass", "E, Pad2 B", 1, 4, 19, 920, 56.5, 62, "Pass", {226, 190, 52}),
      key("P2 Left", "A, Pad2 Left, Pad2 LStickLeft", 2, 2, 85.5, 920, 56.5, 62, "<"),
      key("P2 Right", "D, Pad2 Right, Pad2 LStickRight", 2, 8, 218.5, 920, 56.5, 62, ">"),
      key("P1 Left", "Left, Pad1 Left, Pad1 LStickLeft", 3, 2, 285, 920, 56.5, 62, "<"),
      key("P1 Right", "Right, Pad1 Right, Pad1 LStickRight", 3, 8, 418, 920, 56.5, 62, ">"),
      key("P1 Pass the Ball", "B, Pad1 B", 0, 8, 484.5, 920, 56.5, 62, "Pass", {226, 190, 52}),
      key("P2 Down", "S, Pad2 Down, Pad2 LStickDown", 2, 1, 152, 990, 56.5, 62, "V"),
      key("P1 Down", "Down, Pad1 Down, Pad1 LStickDown", 3, 1, 351.5, 990, 56.5, 62, "V"),
  };
  game.switches = {
      slide("Skill Switch", "2, Pad1 LT", "Skill level", {{"Am", 0, 1}, {"Pro", 0, 0}}, 150, 1080, 70, 16),
      slide("Players Switch", "3, Pad1 Back", "Players", {{"1", 0, 2}, {"2", 0, 0}}, 330, 1080, 70, 16),
  };
  made.chip = Model::Tms1100;
  made.program = {"6010_mp1218", 2048, "c8a79d5aca7e37b637a4d152150acba9f41aad96"};
  made.output_array = {"tms1100_ebaskb2_output.pla", 365, "5a9bb8e1d95a9f6919b05ff9471fa0a8014b8b81"};
  made.wire = wire_basketball_2;
  return made;
}

// ---- Head to Head Boxing ----

constexpr Print kHeadToHeadBoxingPrints[] = {
    {P::Box, 6.8, 1.8, 35.4, 35.4, {204, 204, 204}}, {P::Box, 7.6, 2.6, 33.8, 33.8, {0, 0, 0}},
    {P::Box, 8.6, 3.6, 31.8, 31.8, {204, 204, 204}}, {P::Box, 9, 4, 31, 31, {0, 0, 0}},
    {P::Box, 9.8, 4.8, 29.4, 29.4, {204, 204, 204}}, {P::Box, 4.3, 15, 10, 9, {204, 204, 204}},
    {P::Box, 4.8, 15.4, 10, 8.2, {0, 0, 0}},         {P::Box, 10, 5, 29, 29, {0, 0, 0}},
    {P::Disc, 5.8, 0.8, 3, 3, {204, 204, 204}},      {P::Disc, 40.2, 0.8, 3, 3, {204, 204, 204}},
    {P::Disc, 5.8, 35.2, 3, 3, {204, 204, 204}},     {P::Disc, 40.2, 35.2, 3, 3, {204, 204, 204}},
};
constexpr Lamp kHeadToHeadBoxingLamps[] = {
    {9, 0, L::Digit, 6, 20.4, 3, 2}, {10, 0, L::Digit, 6, 16.6, 3, 2}, {9, 7, L::Box, 20, 7, 4, 1},
    {7, 1, L::Box, 20, 10, 4, 1},    {6, 1, L::Box, 20, 13, 4, 1},     {5, 1, L::Box, 20, 16, 4, 1},
    {4, 1, L::Box, 20, 19, 4, 1},    {3, 1, L::Box, 20, 22, 4, 1},     {2, 1, L::Box, 20, 25, 4, 1},
    {1, 1, L::Box, 20, 28, 4, 1},    {0, 1, L::Box, 20, 31, 4, 1},     {9, 7, L::Disc, 21, 6.5, 2, 2},
    {7, 1, L::Disc, 21, 9.5, 2, 2},  {6, 1, L::Disc, 21, 12.5, 2, 2},  {5, 1, L::Disc, 21, 15.5, 2, 2},
    {4, 1, L::Disc, 21, 18.5, 2, 2}, {3, 1, L::Disc, 21, 21.5, 2, 2},  {2, 1, L::Disc, 21, 24.5, 2, 2},
    {1, 1, L::Disc, 21, 27.5, 2, 2}, {0, 1, L::Disc, 21, 30.5, 2, 2},  {10, 7, L::Box, 25, 7, 4, 1},
    {7, 3, L::Box, 25, 10, 4, 1},    {6, 3, L::Box, 25, 13, 4, 1},     {5, 3, L::Box, 25, 16, 4, 1},
    {4, 3, L::Box, 25, 19, 4, 1},    {3, 3, L::Box, 25, 22, 4, 1},     {2, 3, L::Box, 25, 25, 4, 1},
    {1, 3, L::Box, 25, 28, 4, 1},    {0, 3, L::Box, 25, 31, 4, 1},     {10, 7, L::Disc, 26, 6.5, 2, 2},
    {7, 3, L::Disc, 26, 9.5, 2, 2},  {6, 3, L::Disc, 26, 12.5, 2, 2},  {5, 3, L::Disc, 26, 15.5, 2, 2},
    {4, 3, L::Disc, 26, 18.5, 2, 2}, {3, 3, L::Disc, 26, 21.5, 2, 2},  {2, 3, L::Disc, 26, 24.5, 2, 2},
    {1, 3, L::Disc, 26, 27.5, 2, 2}, {0, 3, L::Disc, 26, 30.5, 2, 2},  {7, 0, L::Box, 19, 8, 1, 2},
    {6, 0, L::Box, 19, 11, 1, 2},    {5, 0, L::Box, 19, 14, 1, 2},     {4, 0, L::Box, 19, 17, 1, 2},
    {3, 0, L::Box, 19, 20, 1, 2},    {2, 0, L::Box, 19, 23, 1, 2},     {1, 0, L::Box, 19, 26, 1, 2},
    {0, 0, L::Box, 19, 29, 1, 2},    {7, 2, L::Box, 24, 8, 1, 2},      {6, 2, L::Box, 24, 11, 1, 2},
    {5, 2, L::Box, 24, 14, 1, 2},    {4, 2, L::Box, 24, 17, 1, 2},     {3, 2, L::Box, 24, 20, 1, 2},
    {2, 2, L::Box, 24, 23, 1, 2},    {1, 2, L::Box, 24, 26, 1, 2},     {0, 2, L::Box, 24, 29, 1, 2},
    {7, 4, L::Box, 29, 8, 1, 2},     {6, 4, L::Box, 29, 11, 1, 2},     {5, 4, L::Box, 29, 14, 1, 2},
    {4, 4, L::Box, 29, 17, 1, 2},    {3, 4, L::Box, 29, 20, 1, 2},     {2, 4, L::Box, 29, 23, 1, 2},
    {1, 4, L::Box, 29, 26, 1, 2},    {0, 4, L::Box, 29, 29, 1, 2},
};
constexpr Scale kHeadToHeadBoxingScale{13.46, -41.6, 3.3};

Game::Outputs wire_head_to_head_boxing(std::uint32_t r, std::uint32_t o) {
  return {r & 0x6FF, o & 0xFF, r & 0x1F, binary_speaker(r & 0x100)};
}

TiGame make_head_to_head_boxing() {
  TiGame made;
  Game& game = made.game;
  game.id = "h2hboxing";
  game.name = "Head to Head Boxing";
  game.maker = "Coleco";
  game.clock_hz = 350'000;
  game.cycles = kPeriods;
  game.grids = 11;
  game.share = 13;
  game.width = 560;
  game.height = 790;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{120, 122, 128}, {}, kHeadToHeadBoxingScale, kHeadToHeadBoxingPrints});
  };
  add_lamps(game.lights, kHeadToHeadBoxingLamps, kHeadToHeadBoxingScale);
  game.buttons = {
      key("P2 Punch", "Q, Pad2 A", 4, 4, 19, 545, 56.5, 62, "Punch", {198, 44, 38}, kWhite),
      key("P2 Up", "W, Pad2 Up, Pad2 LStickUp", 2, 1, 152, 545, 56.5, 62, "^"),
      key("P1 Up", "Up, Pad1 Up, Pad1 LStickUp", 1, 1, 351.5, 545, 56.5, 62, "^"),
      key("P1 Punch", "Space, Pad1 A", 3, 1, 484.5, 545, 56.5, 62, "Punch", {198, 44, 38}, kWhite),
      key("P2 Block", "E, Pad2 B", 4, 8, 19, 615, 56.5, 62, "Block", {226, 190, 52}),
      key("P2 Left", "A, Pad2 Left, Pad2 LStickLeft", 2, 4, 85.5, 615, 56.5, 62, "<"),
      key("P2 Right", "D, Pad2 Right, Pad2 LStickRight", 2, 8, 218.5, 615, 56.5, 62, ">"),
      key("P1 Left", "Left, Pad1 Left, Pad1 LStickLeft", 1, 4, 285, 615, 56.5, 62, "<"),
      key("P1 Right", "Right, Pad1 Right, Pad1 LStickRight", 1, 8, 418, 615, 56.5, 62, ">"),
      key("P1 Block", "B, Pad1 B", 3, 2, 484.5, 615, 56.5, 62, "Block", {226, 190, 52}),
      key("P2 Down", "S, Pad2 Down, Pad2 LStickDown", 2, 2, 152, 685, 56.5, 62, "V"),
      key("P1 Down", "Down, Pad1 Down, Pad1 LStickDown", 1, 2, 351.5, 685, 56.5, 62, "V"),
  };
  game.switches = {
      slide("Players Switch", "3, Pad1 Back", "Players", {{"1", 0, 0}, {"2", 0, 1}}, 245, 768, 70, 16),
  };
  made.chip = Model::Tms1100;
  made.program = {"m34018", 2048, "aa2735088d709fa8d9188c4fb7982a53e3a8c1bc"};
  made.output_array = {"tms1100_h2hboxing_output.pla", 365, "31ee3f779270a23f05f9ad508283d2569ef069f1"};
  made.wire = wire_head_to_head_boxing;
  return made;
}

} // namespace

std::vector<const TiGame*> team_games() {
  static const TiGame kTwoPlayerBaseball = make_two_player_baseball();
  static const TiGame kThreeInOne = make_three_in_one();
  static const TiGame kConicFootball = make_conic_football();
  static const TiGame kConicBasketball = make_conic_basketball();
  static const TiGame kVolleyball = make_volleyball();
  static const TiGame kSuperSports4 = make_super_sports_4();
  static const TiGame kSpaceCruiser = make_space_cruiser();
  static const TiGame kPlaymaker = make_playmaker();
  static const TiGame kDeluxeFootball = make_deluxe_football();
  static const TiGame kFingerBowl = make_finger_bowl();
  static const TiGame kSevenInOne = make_seven_in_one();
  static const TiGame kBasketball2 = make_basketball_2();
  static const TiGame kHeadToHeadBoxing = make_head_to_head_boxing();
  return {&kTwoPlayerBaseball, &kThreeInOne,   &kConicFootball,   &kConicBasketball, &kVolleyball,
          &kSuperSports4,      &kSpaceCruiser, &kPlaymaker,       &kDeluxeFootball,  &kFingerBowl,
          &kSevenInOne,        &kBasketball2,  &kHeadToHeadBoxing};
}

} // namespace vitrine::cores::tms1000
