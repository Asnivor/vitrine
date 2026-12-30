// SPDX-License-Identifier: BSD-3-Clause AND CC0-1.0 AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/hh_cops1.cpp (how the lights, buttons and loudspeakers are wired;
// BSD-3-Clause) and MAME @ db241df3f0 src/mame/layout/{mbaskb, mhockey, mhockeya, msoccer}.lay (where the lights and
// the print lie; CC0-1.0) Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Tables for
// Vitrine's own machine, with the buttons laid out anew.

// Mattel's sports.

#include "cores/handhelds/faces.h"
#include "cores/handhelds/shapes.h"
#include "cores/mm5799/games.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::cores::mm5799 {
namespace {

using namespace handhelds;
using Outputs = Game::Outputs;
using P = Print::Shape;
using L = Lamp::Shape;

// ---- Mattel's three games have one board ----

// A 74154 takes the digits and BLK: two of its outputs are the loudspeaker's sides, seven are lines of lights.
Outputs field(const Pins& pins) {
  const std::uint32_t chosen = pins.blank ? 1u << (((pins.digits >> 1) & 7) | ((pins.digits << 3) & 8)) : 0;
  constexpr std::array<int, 7> kLines = {10, 3, 13, 5, 12, 4, 11};
  std::uint32_t grids = (std::uint32_t{pins.f} << 5) & 0x80; // F3 lights the ball in the goal
  for (std::size_t grid = 0; grid < kLines.size(); ++grid) {
    grids |= ((chosen >> kLines[grid]) & 1u) << grid;
  }
  return {grids, pins.s & 0x7Fu, 0, loud((chosen & 4) != 0) - loud((chosen & 0x40) != 0)};
}

// ---- Basketball ----

constexpr Print kBasketballPrints[] = {
    {P::Box, 2.25, 5, 20.5, 21.15, {204, 204, 204}},
    {P::Box, 2.5, 5.5, 20, 20.65, {0, 0, 0}},
    {P::Disc, 10, 9, 5, 5, {204, 204, 204}},
    {P::Disc, 10.25, 9.25, 4.5, 4.5, {0, 0, 0}},
    {P::Box, 12.38, 8.5, 0.25, 2, {0, 0, 0}},
    {P::Box, 10.1, 11.25, 4.8, 0.25, {204, 204, 204}},
    {P::Box, 10, 5.25, 0.25, 6.25, {204, 204, 204}},
    {P::Box, 14.75, 5.25, 0.5, 6.25, {204, 204, 204}},
    {P::Box, 15, 5.5, 0.5, 8, {0, 0, 0}},
    {P::Disc, 10, 19.25, 5, 5, {204, 204, 204}},
    {P::Disc, 10.25, 19.5, 4.5, 4.5, {0, 0, 0}},
    {P::Box, 2.3, 21.65, 20.4, 4.5, {204, 204, 204}},
    {P::Text, 3, 21.85, 11, 0.6, {3, 3, 3}, "HOME"},
    {P::Text, 11, 21.85, 11, 0.6, {3, 3, 3}, "VISITOR"},
    {P::Box, 5.5, 21.9, 14, 4.25, {153, 89, 26}},
    {P::Box, 2.25, 22.65, 20.5, 3.5, {153, 89, 26}},
    {P::Box, 2.25, 2.5, 20.5, 2.75, {0, 0, 0}},
    {P::Box, 2.25, 2.5, 20.5, 2.75, {153, 89, 26}},
    {P::Box, 10, 22.15, 5, 3.75, {204, 204, 204}},
    {P::Box, 10.25, 22.4, 4.5, 3.25, {0, 0, 0}},
    {P::Disc, 11.25, 4.62, 2.5, 1.5, {204, 204, 204}},
    {P::Disc, 11.5, 4.88, 2, 1, {0, 0, 0}},
    {P::Box, 10, 2.75, 5, 2.1, {204, 204, 204}},
    {P::Box, 10.25, 3, 4.5, 1.55, {0, 0, 0}},
};
constexpr Lamp kBasketballLamps[] = {
    {0, 0, L::Digit, 10.75, 23.02, 1.5, 2}, {1, 0, L::Digit, 12.75, 23.02, 1.5, 2},
    {7, 8, L::Box, 11.95, 5.18, 1.1, 0.4},  {2, 0, L::Box, 3.25, 7.7, 1.1, 0.4},
    {3, 0, L::Box, 7.6, 7.7, 1.1, 0.4},     {4, 0, L::Box, 11.95, 7.7, 1.1, 0.4},
    {5, 0, L::Box, 16.3, 7.7, 1.1, 0.4},    {6, 0, L::Box, 20.65, 7.7, 1.1, 0.4},
    {2, 1, L::Box, 3.25, 11.98, 1.1, 0.4},  {3, 1, L::Box, 7.6, 11.98, 1.1, 0.4},
    {4, 1, L::Box, 11.95, 11.98, 1.1, 0.4}, {5, 1, L::Box, 16.3, 11.98, 1.1, 0.4},
    {6, 1, L::Box, 20.65, 11.98, 1.1, 0.4}, {2, 2, L::Box, 3.25, 16.27, 1.1, 0.4},
    {3, 2, L::Box, 7.6, 16.27, 1.1, 0.4},   {4, 2, L::Box, 11.95, 16.27, 1.1, 0.4},
    {5, 2, L::Box, 16.3, 16.27, 1.1, 0.4},  {6, 2, L::Box, 20.65, 16.27, 1.1, 0.4},
    {2, 3, L::Box, 3.25, 20.55, 1.1, 0.4},  {3, 3, L::Box, 7.6, 20.55, 1.1, 0.4},
    {4, 3, L::Box, 11.95, 20.55, 1.1, 0.4}, {5, 3, L::Box, 16.3, 20.55, 1.1, 0.4},
    {6, 3, L::Box, 20.65, 20.55, 1.1, 0.4},
};
constexpr Scale kBasketballScale{20, -25, -30};

std::uint32_t k_basketball(const Pins& /*pins*/, const Lines& lines) { return lines[0]; }
std::uint32_t f_basketball(const Pins& /*pins*/, const Lines& lines, std::uint32_t f) {
  return (lines[2] & 1) | (f & 2u);
}

MmGame make_basketball() {
  MmGame made;
  Game& game = made.game;
  game.id = "mbaskb";
  game.name = "Basketball";
  game.maker = "Mattel Electronics";
  game.clock_hz = 370'000;
  game.cycles = 4;
  game.grids = 8;
  game.share = 12;
  game.width = 450;
  game.height = 699;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{52, 50, 56}, {"BASKETBALL", {225, 515}, 20}, kBasketballScale, kBasketballPrints});
  };
  add_lamps(game.lights, kBasketballLamps, kBasketballScale);
  game.buttons = {
      key("P1 Up", "Up, Pad1 Up, Pad1 LStickUp", 0, 2, 96, 543, 64, 44, "^"),
      key("P1 Down", "Down, Pad1 Down, Pad1 LStickDown", 0, 8, 96, 639, 64, 44, "V"),
      key("P1 Left", "Left, Pad1 Left, Pad1 LStickLeft", 0, 4, 26, 591, 64, 44, "<"),
      key("P1 Right", "Right, Pad1 Right, Pad1 LStickRight", 0, 1, 166, 591, 64, 44, ">"),
      round_key("Shoot", "Space, Pad1 A", 1, 1, 330, 559, 90, "Shoot", {198, 44, 38}, kWhite),
  };
  game.switches = {
      slide("Skill Switch", "G, Pad1 LT", "Skill level", {{"1", 2, 0}, {"2", 2, 1}}, 240, 663, 70, 16),
  };
  made.program = {"mm4799_c_ncx", "04708c043a763bf92d765095e9551388a1d967e8"};
  made.inb_line = 1;
  made.wire = field;
  made.k = k_basketball;
  made.f = f_basketball;
  return made;
}

// ---- Soccer ----

constexpr Print kSoccerPrints[] = {
    {P::Box, 2.25, 5, 20.5, 21.15, {204, 204, 204}},     {P::Box, 2.5, 5.5, 20, 20.65, {0, 0, 0}},
    {P::Disc, 10, 9.55, 5, 5, {204, 204, 204}},          {P::Disc, 10.25, 9.8, 4.5, 4.5, {0, 0, 0}},
    {P::Box, 6.5, 5.25, 12, 7.75, {204, 204, 204}},      {P::Box, 6.75, 5.5, 11.5, 7.25, {0, 0, 0}},
    {P::Box, 9.25, 5.25, 6.5, 2.25, {204, 204, 204}},    {P::Box, 9.5, 5.5, 6, 1.75, {0, 0, 0}},
    {P::Disc, 10, 19.25, 5, 5, {204, 204, 204}},         {P::Disc, 10.25, 19.5, 4.5, 4.5, {0, 0, 0}},
    {P::Box, 2.3, 21.65, 20.4, 4.5, {204, 204, 204}},    {P::Text, 3, 21.85, 11, 0.6, {3, 3, 3}, "HOME"},
    {P::Text, 11, 21.85, 11, 0.6, {3, 3, 3}, "VISITOR"}, {P::Box, 5.5, 21.9, 14, 4.25, {51, 140, 26}},
    {P::Box, 2.25, 22.65, 20.5, 3.5, {51, 140, 26}},     {P::Box, 2.25, 3.35, 20.5, 1.9, {0, 0, 0}},
    {P::Box, 2.25, 3.35, 20.5, 1.9, {51, 140, 26}},      {P::Box, 10, 22.15, 5, 3.75, {204, 204, 204}},
    {P::Box, 10.25, 22.4, 4.5, 3.25, {0, 0, 0}},         {P::Box, 10, 3.6, 5, 1.8, {204, 204, 204}},
    {P::Box, 10.25, 3.85, 4.5, 1.4, {0, 0, 0}},
};
constexpr Lamp kSoccerLamps[] = {
    {0, 0, L::Digit, 10.75, 23.02, 1.5, 2}, {1, 0, L::Digit, 12.75, 23.02, 1.5, 2},
    {7, 8, L::Box, 11.95, 4.66, 1.1, 0.4},  {2, 0, L::Box, 3.25, 7.7, 1.1, 0.4},
    {3, 0, L::Box, 7.6, 7.7, 1.1, 0.4},     {4, 0, L::Box, 11.95, 7.7, 1.1, 0.4},
    {5, 0, L::Box, 16.3, 7.7, 1.1, 0.4},    {6, 0, L::Box, 20.65, 7.7, 1.1, 0.4},
    {2, 1, L::Box, 3.25, 11.98, 1.1, 0.4},  {3, 1, L::Box, 7.6, 11.98, 1.1, 0.4},
    {4, 1, L::Box, 11.95, 11.98, 1.1, 0.4}, {5, 1, L::Box, 16.3, 11.98, 1.1, 0.4},
    {6, 1, L::Box, 20.65, 11.98, 1.1, 0.4}, {2, 2, L::Box, 3.25, 16.27, 1.1, 0.4},
    {3, 2, L::Box, 7.6, 16.27, 1.1, 0.4},   {4, 2, L::Box, 11.95, 16.27, 1.1, 0.4},
    {5, 2, L::Box, 16.3, 16.27, 1.1, 0.4},  {6, 2, L::Box, 20.65, 16.27, 1.1, 0.4},
    {2, 3, L::Box, 3.25, 20.55, 1.1, 0.4},  {3, 3, L::Box, 7.6, 20.55, 1.1, 0.4},
    {4, 3, L::Box, 11.95, 20.55, 1.1, 0.4}, {5, 3, L::Box, 16.3, 20.55, 1.1, 0.4},
    {6, 3, L::Box, 20.65, 20.55, 1.1, 0.4},
};
constexpr Scale kSoccerScale{20, -25, -47};

MmGame make_soccer() {
  MmGame made;
  Game& game = made.game;
  game.id = "msoccer";
  game.name = "Soccer";
  game.maker = "Mattel Electronics";
  game.clock_hz = 370'000;
  game.cycles = 4;
  game.grids = 8;
  game.share = 12;
  game.width = 450;
  game.height = 682;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{48, 60, 50}, {"SOCCER", {225, 498}, 20}, kSoccerScale, kSoccerPrints});
  };
  add_lamps(game.lights, kSoccerLamps, kSoccerScale);
  game.buttons = {
      key("P1 Up", "Up, Pad1 Up, Pad1 LStickUp", 0, 2, 96, 526, 64, 44, "^"),
      key("P1 Down", "Down, Pad1 Down, Pad1 LStickDown", 0, 8, 96, 622, 64, 44, "V"),
      key("P1 Left", "Left, Pad1 Left, Pad1 LStickLeft", 0, 4, 26, 574, 64, 44, "<"),
      key("P1 Right", "Right, Pad1 Right, Pad1 LStickRight", 0, 1, 166, 574, 64, 44, ">"),
      round_key("Shoot", "Space, Pad1 A", 1, 1, 330, 542, 90, "Shoot", {198, 44, 38}, kWhite),
  };
  game.switches = {
      slide("Skill Switch", "G, Pad1 LT", "Skill level", {{"1", 2, 0}, {"2", 2, 1}}, 240, 646, 70, 16),
  };
  made.program = {"mm4799_c_ndc", "6b3d58f633b4b36f533e9a3b3ca091b2e5ea5018"};
  made.inb_line = 1;
  made.wire = field;
  made.k = k_basketball;
  made.f = f_basketball;
  return made;
}

// ---- Hockey ----

constexpr Print kHockeyPrints[] = {
    {P::Box, 2.25, 4.5, 20.5, 21.65, {0, 0, 0}},
    {P::Text, 2.5, 6.32, 2.5, 0.6, {3, 3, 3}, "PENALTY"},
    {P::Text, 20, 6.32, 2.5, 0.6, {3, 3, 3}, "PENALTY"},
    {P::Box, 4, 9.5, 17, 0.25, {64, 18, 5}},
    {P::Box, 10, 6.5, 5, 3.25, {204, 204, 204}},
    {P::Box, 10, 9.75, 5, 3.25, {64, 18, 5}},
    {P::Box, 10.25, 6.75, 4.5, 2.75, {0, 0, 0}},
    {P::Box, 10.25, 9.75, 4.5, 3, {0, 0, 0}},
    {P::Disc, 5.5, 14, 4, 4, {64, 18, 5}},
    {P::Disc, 5.75, 14.25, 3.5, 3.5, {0, 0, 0}},
    {P::Disc, 15.5, 14, 4, 4, {64, 18, 5}},
    {P::Disc, 15.75, 14.25, 3.5, 3.5, {0, 0, 0}},
    {P::Disc, 10.5, 19.75, 4, 4, {64, 18, 5}},
    {P::Disc, 10.75, 20, 3.5, 3.5, {0, 0, 0}},
    {P::Box, 2.3, 21.65, 20.4, 4.5, {204, 204, 204}},
    {P::Text, 3, 21.85, 11, 0.6, {3, 3, 3}, "HOME"},
    {P::Text, 11, 21.85, 11, 0.6, {3, 3, 3}, "VISITOR"},
    {P::Box, 5.5, 21.9, 14, 4.25, {51, 128, 166}},
    {P::Box, 2.25, 22.65, 20.5, 3.5, {51, 128, 166}},
    {P::Box, 10, 22.15, 5, 3.75, {204, 204, 204}},
    {P::Box, 10.25, 22.4, 4.5, 3.25, {0, 0, 0}},
};
constexpr Lamp kHockeyLamps[] = {
    {0, 0, L::Digit, 10.75, 23.02, 1.5, 2}, {1, 0, L::Digit, 12.75, 23.02, 1.5, 2},
    {7, 8, L::Box, 11.95, 5.4, 1.1, 0.4},   {2, 0, L::Box, 3.25, 7.7, 1.1, 0.4},
    {3, 0, L::Box, 7.6, 7.7, 1.1, 0.4},     {4, 0, L::Box, 11.95, 7.7, 1.1, 0.4},
    {5, 0, L::Box, 16.3, 7.7, 1.1, 0.4},    {6, 0, L::Box, 20.65, 7.7, 1.1, 0.4},
    {2, 1, L::Box, 3.25, 11.98, 1.1, 0.4},  {3, 1, L::Box, 7.6, 11.98, 1.1, 0.4},
    {4, 1, L::Box, 11.95, 11.98, 1.1, 0.4}, {5, 1, L::Box, 16.3, 11.98, 1.1, 0.4},
    {6, 1, L::Box, 20.65, 11.98, 1.1, 0.4}, {2, 2, L::Box, 3.25, 16.27, 1.1, 0.4},
    {3, 2, L::Box, 7.6, 16.27, 1.1, 0.4},   {4, 2, L::Box, 11.95, 16.27, 1.1, 0.4},
    {5, 2, L::Box, 16.3, 16.27, 1.1, 0.4},  {6, 2, L::Box, 20.65, 16.27, 1.1, 0.4},
    {2, 3, L::Box, 3.25, 20.55, 1.1, 0.4},  {3, 3, L::Box, 7.6, 20.55, 1.1, 0.4},
    {4, 3, L::Box, 11.95, 20.55, 1.1, 0.4}, {5, 3, L::Box, 16.3, 20.55, 1.1, 0.4},
    {6, 3, L::Box, 20.65, 20.55, 1.1, 0.4},
};
constexpr Scale kHockeyScale{20, -25, -70};

MmGame make_hockey() {
  MmGame made;
  Game& game = made.game;
  game.id = "mhockey";
  game.name = "Hockey";
  game.maker = "Mattel Electronics";
  game.clock_hz = 370'000;
  game.cycles = 4;
  game.grids = 8;
  game.share = 12;
  game.width = 450;
  game.height = 659;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{46, 54, 70}, {"HOCKEY", {225, 475}, 20}, kHockeyScale, kHockeyPrints});
  };
  add_lamps(game.lights, kHockeyLamps, kHockeyScale);
  game.buttons = {
      key("P1 Up", "Up, Pad1 Up, Pad1 LStickUp", 0, 2, 96, 503, 64, 44, "^"),
      key("P1 Down", "Down, Pad1 Down, Pad1 LStickDown", 0, 8, 96, 599, 64, 44, "V"),
      key("P1 Left", "Left, Pad1 Left, Pad1 LStickLeft", 0, 4, 26, 551, 64, 44, "<"),
      key("P1 Right", "Right, Pad1 Right, Pad1 LStickRight", 0, 1, 166, 551, 64, 44, ">"),
      round_key("Shoot", "Space, Pad1 A", 1, 1, 330, 519, 90, "Shoot", {198, 44, 38}, kWhite),
  };
  game.switches = {
      slide("Skill Switch", "G, Pad1 LT", "Skill level", {{"1", 2, 0}, {"2", 2, 1}}, 240, 623, 70, 16),
  };
  made.program = {"mm4799_c_nfr", "e6c81572f47d93f4c13472f477aac67e05841976"};
  made.inb_line = 1;
  made.wire = field;
  made.k = k_basketball;
  made.f = f_basketball;
  return made;
}

// ---- Hockey (Canada and Europe) ----

constexpr Print kHockeyExportPrints[] = {
    {P::Box, 2.25, 4, 20.5, 22.15, {204, 204, 204}},
    {P::Box, 2.5, 4.5, 20, 21.65, {0, 0, 0}},
    {P::Disc, 10, 19.25, 5, 5, {64, 18, 5}},
    {P::Disc, 10.25, 19.5, 4.5, 4.5, {0, 0, 0}},
    {P::Box, 2.3, 21.65, 20.4, 4.5, {204, 204, 204}},
    {P::Text, 3, 21.85, 11, 0.6, {3, 3, 3}, "HOME"},
    {P::Text, 11, 21.85, 11, 0.6, {3, 3, 3}, "VISITOR"},
    {P::Box, 5.5, 21.9, 14, 4.25, {51, 128, 166}},
    {P::Box, 2.25, 22.65, 20.5, 3.5, {51, 128, 166}},
    {P::Box, 2.25, 2.25, 20.5, 3, {0, 0, 0}},
    {P::Box, 2.25, 2.25, 20.5, 3, {51, 128, 166}},
    {P::Disc, 2.25, 3.25, 4, 4, {204, 204, 204}},
    {P::Disc, 2.5, 3.5, 3.5, 3.5, {0, 0, 0}},
    {P::Disc, 18.75, 3.25, 4, 4, {204, 204, 204}},
    {P::Disc, 19, 3.5, 3.5, 3.5, {0, 0, 0}},
    {P::Box, 4.25, 3.25, 16.5, 10, {204, 204, 204}},
    {P::Box, 4.25, 3.5, 16.5, 10, {0, 0, 0}},
    {P::Box, 2.5, 5.25, 20, 10, {0, 0, 0}},
    {P::Box, 10, 2.75, 5, 3, {204, 204, 204}},
    {P::Box, 10.25, 3, 4.5, 3, {0, 0, 0}},
    {P::Box, 2.5, 15.6, 20, 0.25, {51, 128, 166}},
    {P::Box, 2.5, 5.25, 20, 0.25, {64, 18, 5}},
    {P::Box, 10, 5.25, 5, 2.25, {64, 18, 5}},
    {P::Box, 10.25, 5.5, 4.5, 1.75, {0, 0, 0}},
    {P::Disc, 4.5, 8.5, 5, 5, {64, 18, 5}},
    {P::Disc, 4.75, 8.75, 4.5, 4.5, {0, 0, 0}},
    {P::Disc, 15.5, 8.5, 5, 5, {64, 18, 5}},
    {P::Disc, 15.75, 8.75, 4.5, 4.5, {0, 0, 0}},
    {P::Box, 10, 22.15, 5, 3.75, {204, 204, 204}},
    {P::Box, 10.25, 22.4, 4.5, 3.25, {0, 0, 0}},
};
constexpr Lamp kHockeyExportLamps[] = {
    {0, 0, L::Digit, 10.75, 23.02, 1.5, 2}, {1, 0, L::Digit, 12.75, 23.02, 1.5, 2},
    {7, 8, L::Box, 11.95, 3.95, 1.1, 0.4},  {2, 0, L::Box, 3.25, 7.7, 1.1, 0.4},
    {3, 0, L::Box, 7.6, 7.7, 1.1, 0.4},     {4, 0, L::Box, 11.95, 7.7, 1.1, 0.4},
    {5, 0, L::Box, 16.3, 7.7, 1.1, 0.4},    {6, 0, L::Box, 20.65, 7.7, 1.1, 0.4},
    {2, 1, L::Box, 3.25, 11.98, 1.1, 0.4},  {3, 1, L::Box, 7.6, 11.98, 1.1, 0.4},
    {4, 1, L::Box, 11.95, 11.98, 1.1, 0.4}, {5, 1, L::Box, 16.3, 11.98, 1.1, 0.4},
    {6, 1, L::Box, 20.65, 11.98, 1.1, 0.4}, {2, 2, L::Box, 3.25, 16.27, 1.1, 0.4},
    {3, 2, L::Box, 7.6, 16.27, 1.1, 0.4},   {4, 2, L::Box, 11.95, 16.27, 1.1, 0.4},
    {5, 2, L::Box, 16.3, 16.27, 1.1, 0.4},  {6, 2, L::Box, 20.65, 16.27, 1.1, 0.4},
    {2, 3, L::Box, 3.25, 20.55, 1.1, 0.4},  {3, 3, L::Box, 7.6, 20.55, 1.1, 0.4},
    {4, 3, L::Box, 11.95, 20.55, 1.1, 0.4}, {5, 3, L::Box, 16.3, 20.55, 1.1, 0.4},
    {6, 3, L::Box, 20.65, 20.55, 1.1, 0.4},
};
constexpr Scale kHockeyExportScale{20, -25, -25};

std::uint32_t f_hockey_export(const Pins& /*pins*/, const Lines& lines, std::uint32_t /*f*/) {
  return (lines[2] & 1) | 2u;
}

MmGame make_hockey_export() {
  MmGame made;
  Game& game = made.game;
  game.id = "mhockeya";
  game.name = "Hockey (Canada and Europe)";
  game.maker = "Mattel Electronics";
  game.clock_hz = 370'000;
  game.cycles = 4;
  game.grids = 8;
  game.share = 12;
  game.width = 450;
  game.height = 704;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{46, 54, 70}, {"HOCKEY", {225, 520}, 20}, kHockeyExportScale, kHockeyExportPrints});
  };
  add_lamps(game.lights, kHockeyExportLamps, kHockeyExportScale);
  game.buttons = {
      key("P1 Up", "Up, Pad1 Up, Pad1 LStickUp", 0, 2, 96, 548, 64, 44, "^"),
      key("P1 Down", "Down, Pad1 Down, Pad1 LStickDown", 0, 8, 96, 644, 64, 44, "V"),
      key("P1 Left", "Left, Pad1 Left, Pad1 LStickLeft", 0, 4, 26, 596, 64, 44, "<"),
      key("P1 Right", "Right, Pad1 Right, Pad1 LStickRight", 0, 1, 166, 596, 64, 44, ">"),
      round_key("Shoot", "Space, Pad1 A", 1, 1, 330, 564, 90, "Shoot", {198, 44, 38}, kWhite),
  };
  game.switches = {
      slide("Skill Switch", "G, Pad1 LT", "Skill level", {{"1", 2, 0}, {"2", 2, 1}}, 240, 668, 70, 16),
  };
  made.program = {"mm4799_c_ndc", "6b3d58f633b4b36f533e9a3b3ca091b2e5ea5018"};
  made.inb_line = 1;
  made.wire = field;
  made.k = k_basketball;
  made.f = f_hockey_export;
  return made;
}

} // namespace

std::vector<const MmGame*> sport_games() {
  static const MmGame kBasketball = make_basketball();
  static const MmGame kSoccer = make_soccer();
  static const MmGame kHockey = make_hockey();
  static const MmGame kHockeyExport = make_hockey_export();
  return {&kBasketball, &kSoccer, &kHockey, &kHockeyExport};
}

} // namespace vitrine::cores::mm5799
