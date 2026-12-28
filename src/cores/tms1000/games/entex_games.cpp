// SPDX-License-Identifier: BSD-3-Clause AND CC0-1.0 AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/hh_tms1k.cpp (how the lights, buttons and loudspeakers are wired;
// BSD-3-Clause) and MAME @ db241df3f0 src/mame/layout/{esoccer, ebball, ebball2, ebball3, einvader, raisedvl}.lay
// (where the lights and the print lie; CC0-1.0) Modifications: Copyright (C) 2026 Vitrine contributors,
// GPL-3.0-or-later. Tables for Vitrine's own machine, with the buttons laid out anew.

// Entex's sports, Space Invader and pinball.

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

// The field, which the three baseball games share.
constexpr Print kDiamond[] = {
    {P::Disc, -5, 25, 110, 110, {0, 97, 38}},
    {P::Box, -10, 75, 120, 65, {0, 0, 0}},
    {P::Disc, 15, 45, 70, 70, {51, 10, 13}},
    {P::Box, 0, 85, 100, 40, {0, 0, 0}},
    {P::Box, 15, 75, 70, 26, {51, 10, 13}},
    {P::Disc, 40, 91, 20, 20, {51, 10, 13}},
    {P::Disc, -1.3, 44.7, 10, 10, {0, 0, 0}},
    {P::Disc, 91.3, 44.7, 10, 10, {0, 0, 0}},
    {P::Disc, 18.5, 26.5, 10, 10, {0, 0, 0}},
    {P::Disc, 71.5, 26.5, 10, 10, {0, 0, 0}},
    {P::Disc, 45, 20, 10, 10, {217, 217, 217}},
    {P::Disc, 45.5, 20.5, 9, 9, {0, 0, 0}},
    {P::Text, 36, 21.5, 8, 2.5, {242, 242, 242}, "HOME"},
    {P::Text, 56.5, 21.5, 8, 2.5, {242, 242, 242}, "RUN"},
    {P::Disc, 12, 52, 5, 5, {51, 10, 13}},
    {P::Disc, 47.5, 35, 5, 5, {51, 10, 13}},
    {P::Disc, 83, 52, 5, 5, {51, 10, 13}},
    {P::Box, 46, 71, 0.5, 18.5, {191, 191, 191}},
    {P::Box, 53.5, 71, 0.5, 18.5, {191, 191, 191}},
    {P::Box, 72, 72, 6, 6, {191, 191, 191}},
    {P::Box, 72.5, 72.5, 5, 5, {51, 10, 13}},
    {P::Box, 47, 47, 6, 6, {191, 191, 191}},
    {P::Box, 47.5, 47.5, 5, 5, {51, 10, 13}},
    {P::Box, 22, 72, 6, 6, {191, 191, 191}},
    {P::Box, 22.5, 72.5, 5, 5, {51, 10, 13}},
    {P::Box, 47, 97, 6, 3, {191, 191, 191}},
    {P::Disc, 47, 97, 6, 6, {191, 191, 191}},
    {P::Box, 47.5, 97.5, 5, 2.51, {51, 10, 13}},
    {P::Disc, 47.5, 97.5, 5, 5, {51, 10, 13}},
    {P::Text, 42.5, 108.3, 3, 2.5, {242, 242, 242}, "B"},
    {P::Text, 54.5, 108.3, 3, 2.5, {242, 242, 242}, "B"},
};

// ---- Electronic Soccer ----

constexpr Print kElectronicSoccerPrints[] = {
    {P::Box, 5, 5, 25, 35, {89, 150, 82}},
    {P::Box, 5, 22.85, 25, 0.3, {191, 194, 191}},
    {P::Disc, 15.5, 20.5, 5, 5, {191, 194, 191}},
    {P::Disc, 15.8, 20.8, 4.4, 4.4, {89, 150, 82}},
    {P::Disc, 15.5, 10.3, 5, 5, {191, 194, 191}},
    {P::Disc, 15.8, 10.6, 4.4, 4.4, {89, 150, 82}},
    {P::Disc, 15.5, 30.7, 5, 5, {191, 194, 191}},
    {P::Disc, 15.8, 31, 4.4, 4.4, {89, 150, 82}},
    {P::Box, 12, 7.5, 12, 6.8, {191, 194, 191}},
    {P::Box, 12.3, 7.8, 11.4, 6.2, {89, 150, 82}},
    {P::Box, 12, 31.7, 12, 6.8, {191, 194, 191}},
    {P::Box, 12.3, 32, 11.4, 6.2, {89, 150, 82}},
    {P::Box, 14.2, 8, 7.6, 3.8, {191, 194, 191}},
    {P::Box, 14.5, 8.3, 7, 3.2, {89, 150, 82}},
    {P::Box, 14.2, 34.2, 7.6, 3.8, {191, 194, 191}},
    {P::Box, 14.5, 34.5, 7, 3.2, {89, 150, 82}},
    {P::Disc, 6.7, 6.7, 4, 4, {191, 194, 191}},
    {P::Disc, 25.3, 6.7, 4, 4, {191, 194, 191}},
    {P::Disc, 6.7, 35.3, 4, 4, {191, 194, 191}},
    {P::Disc, 25.3, 35.3, 4, 4, {191, 194, 191}},
    {P::Disc, 7, 7, 3.4, 3.4, {89, 150, 82}},
    {P::Disc, 25.6, 7, 3.4, 3.4, {89, 150, 82}},
    {P::Disc, 7, 35.6, 3.4, 3.4, {89, 150, 82}},
    {P::Disc, 25.6, 35.6, 3.4, 3.4, {89, 150, 82}},
    {P::Box, 7.5, 5, 1.3, 35, {191, 194, 191}},
    {P::Box, 27.2, 5, 1.3, 35, {191, 194, 191}},
    {P::Box, 5, 7.5, 25, 1.3, {191, 194, 191}},
    {P::Box, 5, 37.2, 25, 1.3, {191, 194, 191}},
    {P::Box, 3.5, 5, 5, 35, {46, 117, 94}},
    {P::Box, 27.5, 5, 5, 35, {46, 117, 94}},
    {P::Box, 5, 3.5, 25, 5, {46, 117, 94}},
    {P::Box, 5, 37.5, 25, 5, {46, 117, 94}},
    {P::Box, 14.7, 6.7, 6.6, 2, {191, 194, 191}},
    {P::Box, 15, 7, 6, 1.5, {89, 150, 82}},
    {P::Box, 14.7, 37.3, 6.6, 2, {191, 194, 191}},
    {P::Box, 15, 37.5, 6, 1.5, {89, 150, 82}},
    {P::Text, 30, 23.2, 3, 0.8, {178, 178, 178}, "SCORE"},
    {P::Text, 3, 22, 3, 0.8, {178, 178, 178}, "SCORE"},
};
constexpr Lamp kElectronicSoccerLamps[] = {
    {0, 2, L::Disc, 14.88, 7.38, 1.25, 1.25},  {0, 1, L::Disc, 17.38, 7.38, 1.25, 1.25},
    {0, 0, L::Disc, 19.88, 7.38, 1.25, 1.25},  {1, 3, L::Disc, 9.88, 9.88, 1.25, 1.25},
    {1, 2, L::Disc, 14.88, 9.88, 1.25, 1.25},  {1, 1, L::Disc, 19.88, 9.88, 1.25, 1.25},
    {1, 0, L::Disc, 24.88, 9.88, 1.25, 1.25},  {2, 3, L::Disc, 9.88, 14.88, 1.25, 1.25},
    {2, 2, L::Disc, 14.88, 14.88, 1.25, 1.25}, {2, 1, L::Disc, 19.88, 14.88, 1.25, 1.25},
    {2, 0, L::Disc, 24.88, 14.88, 1.25, 1.25}, {3, 3, L::Disc, 9.88, 19.88, 1.25, 1.25},
    {3, 2, L::Disc, 14.88, 19.88, 1.25, 1.25}, {3, 1, L::Disc, 19.88, 19.88, 1.25, 1.25},
    {3, 0, L::Disc, 24.88, 19.88, 1.25, 1.25}, {4, 3, L::Disc, 9.88, 24.88, 1.25, 1.25},
    {4, 2, L::Disc, 14.88, 24.88, 1.25, 1.25}, {4, 1, L::Disc, 19.88, 24.88, 1.25, 1.25},
    {4, 0, L::Disc, 24.88, 24.88, 1.25, 1.25}, {5, 3, L::Disc, 9.88, 29.88, 1.25, 1.25},
    {5, 2, L::Disc, 14.88, 29.88, 1.25, 1.25}, {5, 1, L::Disc, 19.88, 29.88, 1.25, 1.25},
    {5, 0, L::Disc, 24.88, 29.88, 1.25, 1.25}, {6, 3, L::Disc, 9.88, 34.88, 1.25, 1.25},
    {6, 2, L::Disc, 14.88, 34.88, 1.25, 1.25}, {6, 1, L::Disc, 19.88, 34.88, 1.25, 1.25},
    {6, 0, L::Disc, 24.88, 34.88, 1.25, 1.25}, {7, 2, L::Disc, 14.88, 37.38, 1.25, 1.25},
    {7, 1, L::Disc, 17.38, 37.38, 1.25, 1.25}, {7, 0, L::Disc, 19.88, 37.38, 1.25, 1.25},
    {8, 0, L::Digit, 30.5, 20, 2, 3},          {9, 0, L::Digit, 3.5, 23, 2, 3},
};
constexpr Scale kElectronicSoccerScale{18, -15, -88.6};

Game::Outputs wire_electronic_soccer(std::uint32_t r, std::uint32_t o) {
  return {r & 0x3FF, o & 0x7F, r & 7, binary_speaker(r & 0x400)};
}

TiGame make_electronic_soccer() {
  TiGame made;
  Game& game = made.game;
  game.id = "esoccer";
  game.name = "Electronic Soccer";
  game.maker = "Entex";
  game.clock_hz = 475'000;
  game.cycles = kPeriods;
  game.grids = 10;
  game.share = 12;
  game.width = 600;
  game.height = 860;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface,
              {{18, 18, 20}, {"ELECTRONIC SOCCER", {300, 658}, 18}, kElectronicSoccerScale, kElectronicSoccerPrints});
  };
  add_lamps(game.lights, kElectronicSoccerLamps, kElectronicSoccerScale);
  game.buttons = {
      key("P2 Up", "W, Pad2 Up, Pad2 LStickUp", 1, 8, 84, 680, 58, 48, "^"),
      key("P2 Down", "S, Pad2 Down, Pad2 LStickDown", 1, 1, 84, 784, 58, 48, "V"),
      key("P2 Left", "A, Pad2 Left, Pad2 LStickLeft", 1, 2, 24, 732, 58, 48, "<"),
      key("P2 Right", "D, Pad2 Right, Pad2 LStickRight", 1, 4, 144, 732, 58, 48, ">"),
      key("P1 Up", "Up, Pad1 Up, Pad1 LStickUp", 0, 1, 458, 680, 58, 48, "^"),
      key("P1 Down", "Down, Pad1 Down, Pad1 LStickDown", 0, 8, 458, 784, 58, 48, "V"),
      key("P1 Left", "Left, Pad1 Left, Pad1 LStickLeft", 0, 4, 398, 732, 58, 48, "<"),
      key("P1 Right", "Right, Pad1 Right, Pad1 LStickRight", 0, 2, 518, 732, 58, 48, ">"),
      key("P2 Kick", "Q, Pad2 A", 2, 8, 214, 690, 76, 60, "Kick", {198, 44, 38}, kWhite),
      key("P1 Kick", "Space, Pad1 A", 2, 4, 310, 690, 76, 60, "Kick", {198, 44, 38}, kWhite),
  };
  game.switches = {
      slide("Players Switch", "3, Pad1 Back", "Players", {{"Auto", 2, 1}, {"Manual", 2, 2}}, 240, 800, 120, 16),
  };
  made.chip = Model::Tms1000;
  made.program = {"mp0158.ic1", 1024, "5f6881f8247094abf8cffb17f6e6586e94cff38c"};
  made.output_array = {"tms1000_esoccer_output.pla", 365, "99d07902126b5a1c1abf43340f30d3390da5fa92"};
  made.wire = wire_electronic_soccer;
  return made;
}

// ---- Electronic Baseball ----

constexpr Print kElectronicBaseballPrints[] = {
    {P::Text, 5.5, 2, 8, 3, {102, 102, 102}, "SCORE"},    {P::Text, 86, 2, 8, 3, {102, 102, 102}, "COUNT"},
    {P::Text, 82.5, 7.2, 2, 2.5, {242, 242, 242}, "S"},   {P::Text, 82.5, 11.2, 2, 2.5, {242, 242, 242}, "B"},
    {P::Text, 82.5, 15.2, 2, 2.5, {242, 242, 242}, "O"},  {P::Text, 2.2, 44.5, 3, 2.5, {242, 242, 242}, "3B"},
    {P::Text, 94.8, 44.5, 3, 2.5, {242, 242, 242}, "2B"}, {P::Text, 22, 26.3, 3, 2.5, {242, 242, 242}, "1B"},
    {P::Text, 75, 26.3, 3, 2.5, {242, 242, 242}, "1B"},   {P::Box, 48.5, 108.3, 3, 2.5, {51, 10, 13}},
};
constexpr Lamp kElectronicBaseballLamps[] = {
    {8, 0, L::Digit, 5, 7, 8, 12},
    {7, 0, L::Disc, 85.62, 6.62, 3.75, 3.75},
    {7, 1, L::Disc, 89.62, 6.62, 3.75, 3.75},
    {6, 0, L::Disc, 85.62, 10.62, 3.75, 3.75},
    {6, 1, L::Disc, 89.62, 10.62, 3.75, 3.75},
    {6, 2, L::Disc, 93.62, 10.62, 3.75, 3.75},
    {7, 2, L::Disc, 85.62, 14.62, 3.75, 3.75},
    {7, 3, L::Disc, 89.62, 14.62, 3.75, 3.75},
    {4, 3, L::Disc, 1.83, 47.83, 3.75, 3.75},
    {5, 0, L::Disc, 94.42, 47.83, 3.75, 3.75},
    {5, 3, L::Disc, 21.62, 29.62, 3.75, 3.75},
    {5, 1, L::Disc, 74.62, 29.62, 3.75, 3.75},
    {5, 2, L::Disc, 48.12, 23.12, 3.75, 3.75},
    {4, 2, L::Disc, 12.62, 52.62, 3.75, 3.75},
    {4, 1, L::Disc, 48.12, 35.62, 3.75, 3.75},
    {4, 0, L::Disc, 83.62, 52.62, 3.75, 3.75},
    {2, 3, L::Disc, 48.12, 70.12, 3.75, 3.75},
    {0, 0, L::Disc, 48.12, 75.62, 3.75, 3.75},
    {0, 1, L::Disc, 48.12, 81.12, 3.75, 3.75},
    {0, 2, L::Disc, 48.12, 86.62, 3.75, 3.75},
    {1, 0, L::Disc, 44.62, 92.12, 3.75, 3.75},
    {1, 3, L::Disc, 51.62, 92.12, 3.75, 3.75},
    {3, 0, L::Disc, 69.62, 61.62, 3.75, 3.75},
    {3, 1, L::Disc, 60.62, 52.62, 3.75, 3.75},
    {3, 2, L::Disc, 35.62, 52.62, 3.75, 3.75},
    {3, 3, L::Disc, 26.62, 61.62, 3.75, 3.75},
    {2, 0, L::Disc, 73.12, 73.12, 3.75, 3.75},
    {2, 1, L::Disc, 48.12, 48.12, 3.75, 3.75},
    {2, 2, L::Disc, 23.12, 73.12, 3.75, 3.75},
    {1, 1, L::Disc, 42.12, 98.12, 3.75, 3.75},
    {1, 2, L::Disc, 42.12, 103.62, 3.75, 3.75},
    {0, 3, L::Disc, 48.12, 98.12, 3.75, 3.75},
    {0, 4, L::Disc, 48.12, 103.62, 3.75, 3.75},
    {1, 4, L::Disc, 54.12, 98.12, 3.75, 3.75},
    {1, 5, L::Disc, 54.12, 103.62, 3.75, 3.75},
};
constexpr Scale kElectronicBaseballScale{7, 10, 8};

Game::Outputs wire_electronic_baseball(std::uint32_t r, std::uint32_t o) {
  constexpr std::uint32_t kAlways = 1u << kAlwaysRead;
  return {r & 0x1FF, ~o & 0x7F, (r & 0x3E) | kAlways, binary_speaker(r & 0x200)};
}

TiGame make_electronic_baseball() {
  TiGame made;
  Game& game = made.game;
  game.id = "ebball";
  game.name = "Electronic Baseball";
  game.maker = "Entex";
  game.clock_hz = 375'000;
  game.cycles = kPeriods;
  game.grids = 9;
  game.share = 11;
  game.width = 720;
  game.height = 940;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{20, 20, 22}, {}, kElectronicBaseballScale, kDiamond});
    draw_prints(surface, kElectronicBaseballPrints, kElectronicBaseballScale);
  };
  add_lamps(game.lights, kElectronicBaseballLamps, kElectronicBaseballScale);
  game.buttons = {
      key("P2 Fast Ball", "F, Pad1 X, Pad2 A", 2, 1, 12, 868, 84, 60, "Fast\nBall"),
      key("P2 Change Up", "C, Pad1 Y, Pad2 B", 1, 1, 100, 868, 84, 60, "Change\nUp"),
      key("P2 Curve", "V, Pad1 LB, Pad2 X", 4, 1, 188, 868, 84, 60, "Curve"),
      key("P2 Slider", "L, Pad1 RB, Pad2 Y", 5, 1, 276, 868, 84, 60, "Slider"),
      key("P2 Knuckler", "K, Pad1 RT, Pad2 RB", 3, 1, 364, 868, 84, 60, "Knuckler"),
      key("Change Sides", "Return, Pad1 Start", 1, 2, 516, 868, 76, 60, "Change\nSides"),
      key("P1 Batter", "Space, Pad1 A", kAlwaysRead, 8, 596, 868, 76, 60, "Batter", {198, 44, 38}, kWhite),
  };
  game.switches = {
      slide("Players Switch", "3, Pad1 Back", "Players", {{"Auto", 1, 4}, {"Man", 1, 0}}, 462, 888, 48, 16),
  };
  made.chip = Model::Tms1000;
  made.program = {"mp0914", 1024, "b2fe4b3ca72d6b4c9bfa84d67f64afdc215e7178"};
  made.output_array = {"tms1000_ebball_output.pla", 365, "8d73ee35444299595961225528b153e3a5fe66bf"};
  made.wire = wire_electronic_baseball;
  return made;
}

// ---- Electronic Baseball 2 ----

constexpr Print kElectronicBaseball2Prints[] = {
    {P::Text, 16, 2, 8, 3, {242, 242, 242}, "COUNT"},     {P::Text, 12.5, 7.2, 2, 2.5, {242, 242, 242}, "S"},
    {P::Text, 12.5, 11.2, 2, 2.5, {242, 242, 242}, "B"},  {P::Text, 12.5, 15.2, 2, 2.5, {242, 242, 242}, "O"},
    {P::Text, 52, 2, 12, 3, {242, 242, 242}, "INNING"},   {P::Text, 66, 2, 13, 3, {242, 242, 242}, "VISITOR"},
    {P::Text, 82, 2, 13, 3, {242, 242, 242}, "HOME"},     {P::Box, 79.5, 2, 0.5, 16, {217, 217, 217}},
    {P::Text, 2.2, 44.5, 3, 2.5, {242, 242, 242}, "1B"},  {P::Text, 94.8, 44.5, 3, 2.5, {242, 242, 242}, "1B"},
    {P::Text, 22, 26.3, 3, 2.5, {242, 242, 242}, "3B"},   {P::Text, 75, 26.3, 3, 2.5, {242, 242, 242}, "2B"},
    {P::Text, 48.5, 108.3, 3, 2.5, {242, 242, 242}, "S"},
};
constexpr Lamp kElectronicBaseball2Lamps[] = {
    {4, 0, L::Disc, 15.62, 6.62, 3.75, 3.75},   {4, 1, L::Disc, 19.62, 6.62, 3.75, 3.75},
    {5, 0, L::Disc, 15.62, 10.62, 3.75, 3.75},  {5, 1, L::Disc, 19.62, 10.62, 3.75, 3.75},
    {5, 2, L::Disc, 23.62, 10.62, 3.75, 3.75},  {4, 2, L::Disc, 15.62, 14.62, 3.75, 3.75},
    {4, 3, L::Disc, 19.62, 14.62, 3.75, 3.75},  {0, 0, L::Digit, 54, 7, 7.33, 11},
    {1, 0, L::Digit, 70, 7, 7.33, 11},          {2, 0, L::Digit, 86, 7, 7.33, 11},
    {3, 3, L::Disc, 65.62, 6.62, 3.75, 3.75},   {3, 2, L::Disc, 81.62, 6.62, 3.75, 3.75},
    {3, 1, L::Disc, 65.62, 12.62, 3.75, 3.75},  {3, 0, L::Disc, 81.62, 12.62, 3.75, 3.75},
    {8, 1, L::Disc, 1.83, 47.83, 3.75, 3.75},   {8, 5, L::Disc, 94.42, 47.83, 3.75, 3.75},
    {8, 2, L::Disc, 21.62, 29.62, 3.75, 3.75},  {8, 4, L::Disc, 74.62, 29.62, 3.75, 3.75},
    {8, 3, L::Disc, 48.12, 23.12, 3.75, 3.75},  {7, 4, L::Disc, 12.62, 52.62, 3.75, 3.75},
    {7, 5, L::Disc, 48.12, 35.62, 3.75, 3.75},  {8, 0, L::Disc, 83.62, 52.62, 3.75, 3.75},
    {5, 3, L::Disc, 48.12, 70.12, 3.75, 3.75},  {0, 7, L::Disc, 48.12, 75.62, 3.75, 3.75},
    {1, 7, L::Disc, 48.12, 81.12, 3.75, 3.75},  {2, 7, L::Disc, 48.12, 86.62, 3.75, 3.75},
    {9, 7, L::Disc, 44.62, 92.12, 3.75, 3.75},  {9, 0, L::Disc, 51.62, 92.12, 3.75, 3.75},
    {7, 3, L::Disc, 69.62, 61.62, 3.75, 3.75},  {7, 2, L::Disc, 60.62, 52.62, 3.75, 3.75},
    {7, 1, L::Disc, 35.62, 52.62, 3.75, 3.75},  {7, 0, L::Disc, 26.62, 61.62, 3.75, 3.75},
    {6, 0, L::Disc, 73.12, 73.12, 3.75, 3.75},  {6, 1, L::Disc, 48.12, 48.12, 3.75, 3.75},
    {6, 2, L::Disc, 23.12, 73.12, 3.75, 3.75},  {9, 5, L::Disc, 42.12, 98.12, 3.75, 3.75},
    {9, 4, L::Disc, 42.12, 103.62, 3.75, 3.75}, {6, 3, L::Disc, 48.12, 98.12, 3.75, 3.75},
    {9, 3, L::Disc, 48.12, 103.62, 3.75, 3.75}, {9, 1, L::Disc, 54.12, 98.12, 3.75, 3.75},
    {9, 2, L::Disc, 54.12, 103.62, 3.75, 3.75},
};
constexpr Scale kElectronicBaseball2Scale{7, 10, 8};

Game::Outputs wire_electronic_baseball_2(std::uint32_t r, std::uint32_t o) {
  return {(r ^ 0x7F) & 0x3FF, ~o & 0xFF, r & 0x78, binary_speaker(r & 0x400)};
}

TiGame make_electronic_baseball_2() {
  TiGame made;
  Game& game = made.game;
  game.id = "ebball2";
  game.name = "Electronic Baseball 2";
  game.maker = "Entex";
  game.clock_hz = 350'000;
  game.cycles = kPeriods;
  game.grids = 10;
  game.share = 12;
  game.width = 720;
  game.height = 940;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{20, 20, 22}, {}, kElectronicBaseball2Scale, kDiamond});
    draw_prints(surface, kElectronicBaseball2Prints, kElectronicBaseball2Scale);
  };
  add_lamps(game.lights, kElectronicBaseball2Lamps, kElectronicBaseball2Scale);
  game.buttons = {
      key("P2 Fast Ball", "F, Pad1 X, Pad2 A", 3, 4, 12, 868, 84, 60, "Fast\nBall"),
      key("P2 Change Up", "C, Pad1 Y, Pad2 B", 4, 4, 100, 868, 84, 60, "Change\nUp"),
      key("P2 Curve", "V, Pad1 LB, Pad2 X", 6, 4, 188, 868, 84, 60, "Curve"),
      key("P2 Slider", "L, Pad1 RB, Pad2 Y", 5, 4, 276, 868, 84, 60, "Slider"),
      key("P2 Knuckler", "K, Pad1 RT, Pad2 RB", 6, 1, 364, 868, 84, 60, "Knuckler"),
      key("P1 Steal", "S, Pad1 B", 4, 2, 516, 868, 76, 60, "Steal", {226, 190, 52}),
      key("P1 Batter", "Space, Pad1 A", 3, 8, 596, 868, 76, 60, "Batter", {198, 44, 38}, kWhite),
  };
  game.switches = {
      slide("Players Switch", "3, Pad1 Back", "Players", {{"Auto", 3, 2}, {"Man", 3, 0}}, 462, 888, 48, 16),
  };
  made.chip = Model::Tms1000;
  made.program = {"mp0923", 1024, "a294ce7614b2cdb01c754a7a50d60d807e3f0939"};
  made.output_array = {"tms1000_ebball2_output.pla", 365, "d69e590d288ef99293d86716498f3971528e30de"};
  made.wire = wire_electronic_baseball_2;
  return made;
}

// ---- Electronic Baseball 3 ----

constexpr Print kElectronicBaseball3Prints[] = {
    {P::Text, 6, 2, 8, 3, {242, 242, 242}, "COUNT"},        {P::Text, 2.5, 7.2, 2, 2.5, {242, 242, 242}, "S"},
    {P::Text, 2.5, 11.2, 2, 2.5, {242, 242, 242}, "B"},     {P::Text, 2.5, 15.2, 2, 2.5, {242, 242, 242}, "O"},
    {P::Text, 47.5, 7.3, 12, 3, {242, 242, 242}, "INNING"}, {P::Box, 47, 12, 50, 6, {217, 217, 217}},
    {P::Text, 70, 7.3, 3, 3, {242, 242, 242}, "H"},         {P::Text, 85, 7.3, 3, 3, {242, 242, 242}, "V"},
    {P::Box, 82.5, 1.5, 0.5, 9, {217, 217, 217}},           {P::Text, 2.2, 44.5, 3, 2.5, {242, 242, 242}, "3B"},
    {P::Text, 94.8, 44.5, 3, 2.5, {242, 242, 242}, "2B"},   {P::Text, 22, 26.3, 3, 2.5, {242, 242, 242}, "1B"},
    {P::Text, 75, 26.3, 3, 2.5, {242, 242, 242}, "1B"},     {P::Text, 85, 76, 10, 2.5, {242, 242, 242}, "FOUL"},
    {P::Text, 48.5, 108.3, 3, 2.5, {242, 242, 242}, "S"},
};
constexpr Lamp kElectronicBaseball3Lamps[] = {
    {4, 0, L::Disc, 5.62, 6.62, 3.75, 3.75},   {4, 1, L::Disc, 9.62, 6.62, 3.75, 3.75},
    {3, 0, L::Disc, 5.62, 10.62, 3.75, 3.75},  {3, 1, L::Disc, 9.62, 10.62, 3.75, 3.75},
    {3, 2, L::Disc, 13.62, 10.62, 3.75, 3.75}, {4, 2, L::Disc, 5.62, 14.62, 3.75, 3.75},
    {4, 3, L::Disc, 9.62, 14.62, 3.75, 3.75},  {2, 0, L::Word, 47.5, 12.5, 5, 5, "1"},
    {2, 1, L::Word, 53, 12.5, 5, 5, "2"},      {2, 2, L::Word, 58.5, 12.5, 5, 5, "3"},
    {2, 3, L::Word, 64, 12.5, 5, 5, "4"},      {2, 4, L::Word, 69.5, 12.5, 5, 5, "5"},
    {2, 5, L::Word, 75, 12.5, 5, 5, "6"},      {3, 3, L::Word, 80.5, 12.5, 5, 5, "7"},
    {3, 4, L::Word, 86, 12.5, 5, 5, "8"},      {3, 5, L::Word, 91.5, 12.5, 5, 5, "9"},
    {0, 0, L::Digit, 75, 1.5, 6, 9},           {1, 0, L::Digit, 90, 1.5, 6, 9},
    {9, 2, L::Disc, 1.83, 47.83, 3.75, 3.75},  {9, 4, L::Disc, 94.42, 47.83, 3.75, 3.75},
    {9, 1, L::Disc, 21.62, 29.62, 3.75, 3.75}, {9, 5, L::Disc, 74.62, 29.62, 3.75, 3.75},
    {9, 3, L::Disc, 48.12, 23.12, 3.75, 3.75}, {8, 4, L::Disc, 12.62, 52.62, 3.75, 3.75},
    {8, 5, L::Disc, 48.12, 35.62, 3.75, 3.75}, {9, 0, L::Disc, 83.62, 52.62, 3.75, 3.75},
    {6, 0, L::Disc, 48.12, 70.12, 3.75, 3.75}, {6, 1, L::Disc, 48.12, 75.62, 3.75, 3.75},
    {6, 2, L::Disc, 48.12, 81.12, 3.75, 3.75}, {6, 3, L::Disc, 48.12, 86.62, 3.75, 3.75},
    {7, 3, L::Disc, 44.62, 92.12, 3.75, 3.75}, {5, 3, L::Disc, 51.62, 92.12, 3.75, 3.75},
    {8, 0, L::Disc, 69.62, 61.62, 3.75, 3.75}, {8, 1, L::Disc, 60.62, 52.62, 3.75, 3.75},
    {8, 2, L::Disc, 35.62, 52.62, 3.75, 3.75}, {8, 3, L::Disc, 26.62, 61.62, 3.75, 3.75},
    {5, 0, L::Disc, 73.12, 73.12, 3.75, 3.75}, {5, 1, L::Disc, 48.12, 48.12, 3.75, 3.75},
    {5, 2, L::Disc, 23.12, 73.12, 3.75, 3.75}, {7, 2, L::Disc, 87.62, 79.12, 3.75, 3.75},
    {7, 4, L::Disc, 42.12, 98.12, 3.75, 3.75}, {7, 5, L::Disc, 42.12, 103.62, 3.75, 3.75},
    {6, 4, L::Disc, 48.12, 98.12, 3.75, 3.75}, {6, 5, L::Disc, 48.12, 103.62, 3.75, 3.75},
    {5, 4, L::Disc, 54.12, 98.12, 3.75, 3.75}, {5, 5, L::Disc, 54.12, 103.62, 3.75, 3.75},
    {4, 5, L::Box, 70, 2.2, 1.2, 3.4},         {7, 1, L::Box, 73.2, 2.2, 1.2, 3.4},
    {4, 4, L::Box, 85, 2.2, 1.2, 3.4},         {7, 0, L::Box, 88.2, 2.2, 1.2, 3.4},
};
constexpr Scale kElectronicBaseball3Scale{7, 10, 8};

Game::Outputs wire_electronic_baseball_3(std::uint32_t r, std::uint32_t o) {
  return {r & 0x3FF, o & 0x7F, r & 7, binary_speaker(r & 0x400)};
}

TiGame make_electronic_baseball_3() {
  TiGame made;
  Game& game = made.game;
  game.id = "ebball3";
  game.name = "Electronic Baseball 3";
  game.maker = "Entex";
  game.clock_hz = 7'480'000;
  game.cycles = 132;
  game.grids = 10;
  game.share = 12;
  game.width = 720;
  game.height = 940;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{20, 20, 22}, {}, kElectronicBaseball3Scale, kDiamond});
    draw_prints(surface, kElectronicBaseball3Prints, kElectronicBaseball3Scale);
  };
  add_lamps(game.lights, kElectronicBaseball3Lamps, kElectronicBaseball3Scale);
  game.buttons = {
      key("P2 Fast Ball", "F, Pad1 X, Pad2 A", 0, 1, 12, 868, 72, 60, "Fast\nBall"),
      key("P2 Change Up", "C, Pad1 Y, Pad2 B", 0, 2, 88, 868, 72, 60, "Change\nUp"),
      key("P2 Curve", "V, Pad1 LB, Pad2 X", 0, 8, 164, 868, 72, 60, "Curve"),
      key("P2 Slider", "L, Pad1 RB, Pad2 Y", 0, 4, 240, 868, 72, 60, "Slider"),
      key("P2 Knuckler", "K, Pad1 RT, Pad2 RB", 1, 1, 316, 868, 72, 60, "Knuckler"),
      key("P2 Steal Defense", "D, Pad1 RStick, Pad2 LB", 1, 8, 392, 868, 72, 60, "Steal\nDefense"),
      key("P1 Bunt", "B, Pad1 LStick", 2, 2, 468, 868, 76, 60, "Bunt", {226, 190, 52}),
      key("P1 Steal", "S, Pad1 B", 1, 2, 548, 868, 76, 60, "Steal", {226, 190, 52}),
      key("P1 Batter", "Space, Pad1 A", 1, 4, 628, 868, 76, 60, "Batter", {198, 44, 38}, kWhite),
  };
  game.switches = {
      slide("Skill Switch", "2, Pad1 LT", "Skill level", {{"Am", 2, 0, 132}, {"Pro", 2, 0, 102}}, 600, 800, 60, 16),
      slide("Players Switch", "3, Pad1 Back", "Players", {{"Auto", 2, 1}, {"Man", 2, 0}}, 600, 838, 60, 16),
  };
  made.chip = Model::Tms1100;
  made.program = {"6007_mp1204", 2048, "9481ae244152187d85349d1a08e439e798182938"};
  made.output_array = {"tms1100_ebball3_output.pla", 365, "6eae12503364cfb1f863df0e57970d3e766ec165"};
  made.wire = wire_electronic_baseball_3;
  return made;
}

// ---- Space Invader ----

constexpr Print kSpaceInvaderPrints[] = {
    {P::Box, -0.6, 4.3, 21.6, 29.4, {10, 8, 10}},
    {P::Text, 7, 8.4, 6, 0.7, {200, 200, 200}, "SCORE"},
};
constexpr Lamp kSpaceInvaderLamps[] = {
    {0, 0, L::Saucer, 0.1, 10, 2.2, 2.2},    {0, 1, L::Saucer, 3.7, 10, 2.2, 2.2},
    {0, 2, L::Saucer, 7.3, 10, 2.2, 2.2},    {0, 3, L::Saucer, 10.9, 10, 2.2, 2.2},
    {0, 4, L::Saucer, 14.4, 10, 2.2, 2.2},   {0, 5, L::Saucer, 17.8, 10, 2.2, 2.2},
    {1, 0, L::Rocket, 0.1, 13.1, 2.2, 2.2},  {1, 1, L::Rocket, 3.7, 13.1, 2.2, 2.2},
    {1, 2, L::Rocket, 7.3, 13.1, 2.2, 2.2},  {1, 3, L::Rocket, 10.9, 13.1, 2.2, 2.2},
    {1, 4, L::Rocket, 14.4, 13.1, 2.2, 2.2}, {1, 5, L::Rocket, 17.8, 13.1, 2.2, 2.2},
    {2, 0, L::Rocket, 0.1, 16.2, 2.2, 2.2},  {2, 1, L::Rocket, 3.7, 16.2, 2.2, 2.2},
    {2, 2, L::Rocket, 7.3, 16.2, 2.2, 2.2},  {2, 3, L::Rocket, 10.9, 16.2, 2.2, 2.2},
    {2, 4, L::Rocket, 14.4, 16.2, 2.2, 2.2}, {2, 5, L::Rocket, 17.8, 16.2, 2.2, 2.2},
    {3, 0, L::Rocket, 0.1, 19.4, 2.2, 2.2},  {3, 1, L::Rocket, 3.7, 19.4, 2.2, 2.2},
    {3, 2, L::Rocket, 7.3, 19.4, 2.2, 2.2},  {3, 3, L::Rocket, 10.9, 19.4, 2.2, 2.2},
    {3, 4, L::Rocket, 14.4, 19.4, 2.2, 2.2}, {3, 5, L::Rocket, 17.8, 19.4, 2.2, 2.2},
    {4, 0, L::Rocket, 0.1, 22.5, 2.2, 2.2},  {4, 1, L::Rocket, 3.7, 22.5, 2.2, 2.2},
    {4, 2, L::Rocket, 7.3, 22.5, 2.2, 2.2},  {4, 3, L::Rocket, 10.9, 22.5, 2.2, 2.2},
    {4, 4, L::Rocket, 14.4, 22.5, 2.2, 2.2}, {4, 5, L::Rocket, 17.8, 22.5, 2.2, 2.2},
    {5, 0, L::Rocket, 0.1, 25.6, 2.2, 2.2},  {5, 1, L::Rocket, 3.7, 25.6, 2.2, 2.2},
    {5, 2, L::Rocket, 7.3, 25.6, 2.2, 2.2},  {5, 3, L::Rocket, 10.9, 25.6, 2.2, 2.2},
    {5, 4, L::Rocket, 14.4, 25.6, 2.2, 2.2}, {5, 5, L::Rocket, 17.8, 25.6, 2.2, 2.2},
    {0, 6, L::Bunker, 3.7, 28.3, 2.2, 2.2},  {0, 7, L::Bunker, 14.4, 28.3, 2.2, 2.2},
    {6, 0, L::Gun, 0.1, 30.7, 2.2, 2.2},     {6, 1, L::Gun, 3.7, 30.7, 2.2, 2.2},
    {6, 2, L::Gun, 7.2, 30.7, 2.2, 2.2},     {6, 3, L::Gun, 10.8, 30.7, 2.2, 2.2},
    {6, 4, L::Gun, 14.3, 30.7, 2.2, 2.2},    {6, 5, L::Gun, 17.8, 30.7, 2.2, 2.2},
    {9, 0, L::Digit, 7.4, 4.9, 2.1, 3.2},    {8, 0, L::Digit, 9.5, 4.9, 2.1, 3.2},
    {7, 0, L::Digit, 11.6, 4.9, 2.1, 3.2},
};
constexpr Scale kSpaceInvaderScale{26, 36, -90};

Game::Outputs wire_space_invader(std::uint32_t r, std::uint32_t o) {
  constexpr std::uint32_t kAlways = 1u << kAlwaysRead;
  return {r & 0x3FF, o & 0xFF, kAlways, binary_speaker(r & 0x400)};
}

TiGame make_space_invader() {
  TiGame made;
  Game& game = made.game;
  game.id = "einvader";
  game.name = "Space Invader";
  game.maker = "Entex";
  game.clock_hz = 1'600'000;
  game.cycles = 30;
  game.grids = 10;
  game.share = 12;
  game.width = 600;
  game.height = 900;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{30, 32, 38}, {"SPACE INVADER", {300, 804}, 20}, kSpaceInvaderScale, kSpaceInvaderPrints});
  };
  add_lamps(game.lights, kSpaceInvaderLamps, kSpaceInvaderScale);
  game.buttons = {
      key("P1 Left", "Left, Pad1 Left, Pad1 LStickLeft", kAlwaysRead, 2, 40, 824, 96, 56, "<"),
      key("P1 Right", "Right, Pad1 Right, Pad1 LStickRight", kAlwaysRead, 4, 146, 824, 96, 56, ">"),
      key("P1 Fire", "Space, Pad1 A", kAlwaysRead, 1, 444, 824, 116, 56, "Fire", {198, 44, 38}, kWhite),
  };
  game.switches = {
      slide("Skill Switch", "2, Pad1 LT", "Skill level", {{"Am", kAlwaysRead, 0, 30}, {"Pro", kAlwaysRead, 8, 24}}, 300,
            846, 80, 16),
  };
  made.chip = Model::Tms1100;
  made.program = {"mp1211", 2048, "d7d54921dab22bb0c2956c896a5d5b56b6f64969"};
  made.output_array = {"tms1100_einvader_output.pla", 365, "61cace1eb09244663de98d8fb04d9459b19668fd"};
  made.wire = wire_space_invader;
  return made;
}

// ---- Raise the Devil ----

constexpr Print kRaiseTheDevilPrints[] = {
    {P::Box, 52, 2, 196, 310, {24, 10, 14}},
    {P::Box, 116, 314, 62, 28, {8, 6, 6}},
    {P::Disc, 101, 249, 42, 42, {96, 22, 26}},
    {P::Disc, 143, 249, 42, 42, {96, 22, 26}},
    {P::Disc, 130, 100, 26, 26, {120, 70, 20}},
    {P::Disc, 93, 88, 26, 26, {120, 70, 20}},
    {P::Disc, 166, 88, 26, 26, {120, 70, 20}},
    {P::Text, 60, 300, 60, 7, {230, 170, 40}, "RAISE"},
    {P::Text, 184, 300, 56, 7, {230, 170, 40}, "THE DEVIL"},
};
constexpr Lamp kRaiseTheDevilLamps[] = {
    {2, 0, L::Digit, 121, 318, 13, 20},  {1, 0, L::Digit, 134, 318, 13, 20},  {0, 0, L::Digit, 147, 318, 13, 20},
    {3, 0, L::Disc, 233.5, 224.5, 9, 9}, {3, 1, L::Disc, 233.5, 188.5, 9, 9}, {3, 2, L::Disc, 233.5, 152.5, 9, 9},
    {3, 3, L::Disc, 233.5, 117.5, 9, 9}, {3, 4, L::Disc, 215.5, 45.5, 9, 9},  {4, 0, L::Disc, 160.5, 10.5, 9, 9},
    {4, 1, L::Disc, 116.5, 10.5, 9, 9},  {4, 2, L::Disc, 61.5, 45.5, 9, 9},   {4, 3, L::Disc, 97.5, 56.5, 9, 9},
    {4, 4, L::Disc, 138.5, 56.5, 9, 9},  {4, 5, L::Disc, 182.5, 56.5, 9, 9},  {5, 0, L::Disc, 174.5, 96.5, 9, 9},
    {5, 1, L::Disc, 138.5, 108.5, 9, 9}, {5, 2, L::Disc, 101.5, 96.5, 9, 9},  {7, 2, L::Disc, 124.5, 139.5, 9, 9},
    {7, 3, L::Disc, 151.5, 139.5, 9, 9}, {5, 3, L::Disc, 174.5, 163.5, 9, 9}, {5, 4, L::Disc, 101.5, 163.5, 9, 9},
    {6, 0, L::Disc, 87.5, 199.5, 9, 9},  {6, 1, L::Disc, 186.5, 199.5, 9, 9}, {6, 2, L::Disc, 217.5, 231.5, 9, 9},
    {6, 3, L::Disc, 138.5, 229.5, 9, 9}, {6, 4, L::Disc, 56.5, 231.5, 9, 9},  {8, 4, L::Disc, 113.5, 248.5, 9, 9},
    {9, 4, L::Disc, 163.5, 248.5, 9, 9}, {9, 5, L::Disc, 156.5, 269.5, 9, 9}, {8, 5, L::Disc, 120.5, 269.5, 9, 9},
    {6, 5, L::Disc, 138.5, 291.5, 9, 9}, {7, 4, L::Disc, 138.5, 175.5, 9, 9}, {7, 0, L::Disc, 96.5, 268.5, 9, 9},
    {7, 1, L::Disc, 180.5, 268.5, 9, 9}, {8, 0, L::Disc, 120.5, 256.5, 9, 9}, {8, 1, L::Disc, 108.5, 262.5, 9, 9},
    {8, 2, L::Disc, 108.5, 274.5, 9, 9}, {8, 3, L::Disc, 120.5, 280.5, 9, 9}, {9, 2, L::Disc, 156.5, 280.5, 9, 9},
    {9, 3, L::Disc, 168.5, 274.5, 9, 9}, {9, 0, L::Disc, 168.5, 262.5, 9, 9}, {9, 1, L::Disc, 156.5, 256.5, 9, 9},
};
constexpr Scale kRaiseTheDevilScale{2.45, -117.5, 6};

Game::Outputs wire_raise_the_devil(std::uint32_t r, std::uint32_t o) {
  return {r & 0x3FF, o & 0x7F, r & 3, binary_speaker(r & 0x400)};
}

TiGame make_raise_the_devil() {
  TiGame made;
  Game& game = made.game;
  game.id = "raisedvl";
  game.name = "Raise the Devil";
  game.maker = "Entex";
  game.clock_hz = 5'950'000;
  game.cycles = 102;
  game.grids = 10;
  game.share = 12;
  game.width = 500;
  game.height = 940;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{120, 24, 26}, {}, kRaiseTheDevilScale, kRaiseTheDevilPrints});
  };
  add_lamps(game.lights, kRaiseTheDevilLamps, kRaiseTheDevilScale);
  game.buttons = {
      key("Left Flipper", "Left, Z, Pad1 LB, Pad1 Left", 0, 2, 20, 862, 120, 60, "Left"),
      key("Shoot", "Space, Down, Pad1 A", 0, 1, 150, 862, 90, 60, "Shoot", {198, 44, 38}, kWhite),
      key("Right Flipper", "Right, M, Pad1 RB, Pad1 Right", 0, 4, 360, 862, 120, 60, "Right"),
  };
  game.switches = {
      slide("Skill Switch", "2, Pad1 LT", "Skill level",
            {{"1", 1, 0, 102}, {"2", 1, 0, 84}, {"3", 1, 1, 84}, {"4", 1, 1, 77}}, 252, 888, 96, 16),
  };
  made.chip = Model::Tms1100;
  made.program = {"mp1221", 2048, "214249406fcaf44efc6350022bd534e59ec69c88"};
  made.output_array = {"tms1100_raisedvl_output.pla", 365, "6eae12503364cfb1f863df0e57970d3e766ec165"};
  made.wire = wire_raise_the_devil;
  return made;
}

} // namespace

std::vector<const TiGame*> entex_games() {
  static const TiGame kElectronicSoccer = make_electronic_soccer();
  static const TiGame kElectronicBaseball = make_electronic_baseball();
  static const TiGame kElectronicBaseball2 = make_electronic_baseball_2();
  static const TiGame kElectronicBaseball3 = make_electronic_baseball_3();
  static const TiGame kSpaceInvader = make_space_invader();
  static const TiGame kRaiseTheDevil = make_raise_the_devil();
  return {&kElectronicSoccer,    &kElectronicBaseball, &kElectronicBaseball2,
          &kElectronicBaseball3, &kSpaceInvader,       &kRaiseTheDevil};
}

} // namespace vitrine::cores::tms1000
