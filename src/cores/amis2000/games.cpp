// SPDX-License-Identifier: BSD-3-Clause AND CC0-1.0 AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/wildfire.cpp (how the lights and buttons are wired; BSD-3-Clause)
// and MAME @ db241df3f0 src/mame/layout/{wildfire}.lay (where the lights and the print lie; CC0-1.0)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Tables for Vitrine's own machine, with
// the buttons laid out anew.

// Parker Brothers' Wildfire. The table is drawn by us: the real one is printed on the case.

#include "cores/amis2000/games.h"

#include "cores/handhelds/faces.h"
#include "cores/handhelds/shapes.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::amis2000 {
namespace {

using namespace handhelds;
using P = Print::Shape;
using L = Lamp::Shape;

// ---- Wildfire ----

constexpr Print kWildfirePrints[] = {
    {P::Box, 4, -2, 92.5, 174, {196, 150, 60}},    {P::Box, 5.2, -0.8, 90.1, 171.6, {22, 30, 64}},
    {P::Box, 37, -0.8, 26, 13.6, {10, 10, 12}},    {P::Box, 88.6, 62, 0.9, 78, {196, 150, 60}},
    {P::Box, 37, 12.8, 26, 0.8, {196, 150, 60}},   {P::Disc, 30.9, 39.9, 11.2, 11.2, {176, 60, 34}},
    {P::Disc, 31.9, 40.9, 9.2, 9.2, {22, 30, 64}}, {P::Disc, 43.9, 37.9, 11.2, 11.2, {176, 60, 34}},
    {P::Disc, 44.9, 38.9, 9.2, 9.2, {22, 30, 64}}, {P::Disc, 56.9, 39.9, 11.2, 11.2, {176, 60, 34}},
    {P::Disc, 57.9, 40.9, 9.2, 9.2, {22, 30, 64}}, {P::Disc, 30.9, 53.9, 11.2, 11.2, {196, 150, 60}},
    {P::Disc, 31.9, 54.9, 9.2, 9.2, {22, 30, 64}}, {P::Disc, 48.4, 61.9, 11.2, 11.2, {196, 150, 60}},
    {P::Disc, 49.4, 62.9, 9.2, 9.2, {22, 30, 64}}, {P::Disc, 61.4, 55.4, 11.2, 11.2, {196, 150, 60}},
    {P::Disc, 62.4, 56.4, 9.2, 9.2, {22, 30, 64}}, {P::Text, 34, 16, 32, 4.6, {176, 60, 34}, "WILDFIRE"},
};
constexpr Lamp kWildfireLamps[] = {
    {0, 0, L::Digit, 38.9, 0, 6.6, 11.5},
    {1, 0, L::Digit, 46.9, 0, 6.6, 11.5},
    {2, 0, L::Digit, 54.9, 0, 6.6, 11.5},
    {10, 7, L::Disc, 90.5, 135, 4, 4},
    {10, 0, L::Disc, 90.5, 117, 4, 4},
    {10, 1, L::Disc, 90.5, 99, 4, 4},
    {10, 2, L::Disc, 90.5, 81.5, 4, 4},
    {10, 3, L::Disc, 90.5, 63.5, 4, 4},
    {10, 4, L::Disc, 84, 46, 4, 4},
    {10, 5, L::Disc, 73, 32.5, 4, 4},
    {8, 6, L::Disc, 60.5, 26, 4, 4},
    {7, 6, L::Disc, 47.5, 23.5, 4, 4},
    {6, 6, L::Disc, 34.5, 26, 4, 4},
    {5, 6, L::Disc, 21.5, 32.5, 4, 4},
    {6, 5, L::Disc, 34.5, 43.5, 4, 4},
    {7, 5, L::Disc, 47.5, 41.5, 4, 4},
    {8, 5, L::Disc, 60.5, 43.5, 4, 4},
    {9, 4, L::Disc, 73, 54.5, 4, 4},
    {8, 4, L::Disc, 65, 59, 4, 4},
    {7, 4, L::Disc, 52, 65.5, 4, 4},
    {11, 2, L::Disc, 34.5, 57.5, 4, 4},
    {5, 5, L::Disc, 21.5, 54.5, 4, 4},
    {4, 5, L::Disc, 6.5, 57.5, 4, 4},
    {4, 4, L::Disc, 15.5, 72.5, 4, 4},
    {5, 4, L::Disc, 26, 68, 4, 4},
    {6, 3, L::Disc, 41, 72.5, 4, 4},
    {7, 3, L::Disc, 58.5, 81.5, 4, 4},
    {11, 1, L::Disc, 66.5, 72.5, 4, 4},
    {9, 3, L::Disc, 80, 72.5, 4, 4},
    {9, 2, L::Disc, 77.5, 90, 4, 4},
    {8, 2, L::Disc, 60.5, 99, 4, 4},
    {11, 0, L::Disc, 47.5, 90, 4, 4},
    {5, 3, L::Disc, 30.5, 81.5, 4, 4},
    {4, 3, L::Disc, 17.5, 90, 4, 4},
    {5, 2, L::Disc, 32.5, 90, 4, 4},
    {5, 1, L::Disc, 21.5, 108, 4, 4},
    {11, 7, L::Disc, 32.5, 108, 4, 4},
    {7, 1, L::Disc, 47.5, 112.5, 4, 4},
    {9, 1, L::Disc, 73, 108, 4, 4},
    {5, 0, L::Disc, 13, 126, 4, 4},
    {6, 1, L::Disc, 32.5, 121.5, 4, 4},
    {8, 1, L::Disc, 63, 121.5, 4, 4},
    {5, 7, L::Disc, 13, 148.5, 4, 4},
    {6, 0, L::Disc, 26, 139, 4, 4},
    {7, 0, L::Disc, 43, 135, 4, 4},
    {8, 0, L::Disc, 51.5, 135, 4, 4},
    {9, 0, L::Disc, 69, 139, 4, 4},
    {6, 7, L::Disc, 38.5, 152.5, 4, 4},
    {7, 7, L::Disc, 47.5, 152.5, 4, 4},
    {8, 7, L::Disc, 56.5, 152.5, 4, 4},
    {9, 7, L::Disc, 47.5, 166, 4, 4},
    {3, 3, L::Disc, 21.5, 41.5, 4, 4},
    {11, 6, L::Rising, 10.8, 66.1, 3.9, 8.9},
    {11, 5, L::Rising, 28.6, 115.9, 7.6, 6.1},
    {11, 4, L::Rising, 78.7, 105.3, 5, 8.4},
    {11, 3, L::Box, 10.7, 155, 9.2, 2.2},
    {3, 6, L::Falling, 57.3, 146.6, 7.5, 7.8},
    {3, 6, L::Falling, 76.3, 84.2, 8.2, 4.3},
    {3, 5, L::Rising, 34.2, 146.6, 7.5, 7.8},
    {3, 5, L::Rising, 14.2, 84.2, 8.7, 5.3},
};
constexpr Scale kWildfireScale{4.5, 81, 18};

Game make_wildfire() {
  Game game;
  game.id = "wildfire";
  game.name = "Wildfire";
  game.maker = "Parker Brothers";
  game.clock_hz = 850'000;
  game.cycles = 4;
  game.grids = 12;
  game.share = 12;
  game.width = 605;
  game.height = 801;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) { draw_face(surface, {{38, 34, 32}, {}, kWildfireScale, kWildfirePrints}); };
  add_lamps(game.lights, kWildfireLamps, kWildfireScale);
  game.buttons = {
      key("Left Flipper", "Z, Left, Pad1 LB, Pad1 Left", 0, 2, 10, 611, 72, 72, "Left", {198, 44, 38}, kWhite),
      key("Right Flipper", "/, Right, Pad1 RB, Pad1 B", 0, 4, 523, 611, 72, 72, "Right", {198, 44, 38}, kWhite),
      key("Shooter", "Space, Pad1 A, Pad1 Down", 0, 1, 523, 711, 72, 60, "Shooter", {226, 190, 52}),
  };
  return game;
}

} // namespace

std::span<const Game* const> games() {
  static const Game kWildfire = make_wildfire();
  static constexpr std::array<const Game*, 1> kGames = {&kWildfire};
  return kGames;
}

} // namespace vitrine::cores::amis2000
