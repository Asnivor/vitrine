// SPDX-License-Identifier: BSD-3-Clause AND CC0-1.0 AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/hh_cops1.cpp (the keys; BSD-3-Clause) and MAME @ db241df3f0
// src/mame/layout/qkracer.lay (where the lights lie; CC0-1.0)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. The keys laid out anew.

#include "cores/handhelds/quizkid_racer.h"

#include "cores/handhelds/faces.h"
#include "cores/handhelds/shapes.h"

namespace vitrine::cores::handhelds {
namespace {

using P = Print::Shape;
using L = Lamp::Shape;

constexpr Print kQuizkidRacerPrints[] = {
    {P::Box, -3, -3, 95.6, 21, {30, 6, 8}},
};
constexpr Lamp kQuizkidRacerLamps[] = {
    {0, 0, L::Digit, 0, 0, 10, 15},     {1, 0, L::Digit, 10, 0, 10, 15},     {3, 0, L::Digit, 30, 0, 10, 15},
    {4, 0, L::Digit, 40, 0, 10, 15},    {5, 0, L::Digit, 50, 3.5, 10, 15},   {6, 0, L::Digit, 60, 0, 10, 15},
    {7, 0, L::Digit, 70, 0, 10, 15},    {2, 4, L::Box, 20.75, 7, 8.5, 1},    {2, 0, L::Box, 24.5, 2.5, 1, 4},
    {2, 3, L::Box, 24.5, 8.5, 1, 4},    {2, 5, L::Falling, 21, 2.8, 4, 4.7}, {2, 1, L::Rising, 25, 2.8, 4, 4.7},
    {2, 2, L::Rising, 21, 7.5, 4, 4.7}, {2, 6, L::Falling, 25, 7.5, 4, 4.7},
};
constexpr Lamp kQuizkidRacerLamps2[] = {
    {8, 8, L::Disc, 84, 5, 6, 6},
};
constexpr Scale kQuizkidRacerScale{5, 36, 44};

} // namespace

void add_quizkid_racer(Game& game) {
  game.maker = "National Semiconductor";
  game.grids = 9;
  game.share = 10;
  game.width = 520;
  game.height = 640;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{172, 118, 28}, {"QUIZKID RACER", {260, 164}, 20}, kQuizkidRacerScale, kQuizkidRacerPrints});
  };
  add_lamps(game.lights, kQuizkidRacerLamps, kQuizkidRacerScale);
  add_lamps(game.lights, kQuizkidRacerLamps2, kQuizkidRacerScale, {60, 240, 80});
  game.buttons = {
      key("Amateur", "A, Pad1 Start", 0, 1, 40, 194, 100, 68, "Amateur", {52, 98, 186}, kWhite),
      key("Pro", "P, Pad1 Back", 0, 2, 152, 194, 100, 68, "Pro", {52, 98, 186}, kWhite),
      key("Complex", "C, Pad1 X", 0, 4, 264, 194, 100, 68, "Complex", {52, 98, 186}, kWhite),
      key("Tables", "T, Pad1 B", 0, 8, 376, 194, 100, 68, "Tables", {52, 98, 186}, kWhite),
      key("Key 7", "7, Keypad 7, Pad1 LB", 1, 1, 40, 278, 100, 68, "7"),
      key("Key 8", "8, Keypad 8, Pad1 Up", 1, 2, 152, 278, 100, 68, "8"),
      key("Key 9", "9, Keypad 9, Pad1 RB", 1, 4, 264, 278, 100, 68, "9"),
      key("Divide", "/, Keypad /, Pad1 RStickLeft", 1, 8, 376, 278, 100, 68, "/", {226, 190, 52}),
      key("Key 4", "4, Keypad 4, Pad1 Left", 2, 1, 40, 362, 100, 68, "4"),
      key("Key 5", "5, Keypad 5, Pad1 A", 2, 2, 152, 362, 100, 68, "5"),
      key("Key 6", "6, Keypad 6, Pad1 Right", 2, 4, 264, 362, 100, 68, "6"),
      key("Times", "X, Keypad *, Pad1 RStickRight", 2, 8, 376, 362, 100, 68, "x", {226, 190, 52}),
      key("Key 1", "1, Keypad 1, Pad1 LT", 3, 1, 40, 446, 100, 68, "1"),
      key("Key 2", "2, Keypad 2, Pad1 Down", 3, 2, 152, 446, 100, 68, "2"),
      key("Key 3", "3, Keypad 3, Pad1 RT", 3, 4, 264, 446, 100, 68, "3"),
      key("Minus", "-, Keypad -, Pad1 RStickDown", 3, 8, 376, 446, 100, 68, "-", {226, 190, 52}),
      key("Slow", "S, Pad1 LStick", 4, 1, 40, 530, 100, 68, "Slow", {60, 150, 72}, kWhite),
      key("Key 0", "0, Keypad 0, Pad1 Y", 4, 4, 152, 530, 100, 68, "0"),
      key("Fast", "F, Pad1 RStick", 4, 2, 264, 530, 100, 68, "Fast", {198, 44, 38}, kWhite),
      key("Plus", "=, Keypad Plus, Pad1 RStickUp", 4, 8, 376, 530, 100, 68, "+", {226, 190, 52}),
  };
}

} // namespace vitrine::cores::handhelds
