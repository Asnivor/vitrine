// SPDX-License-Identifier: BSD-3-Clause AND CC0-1.0 AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/hh_cops1.cpp (how the lights, buttons and loudspeakers are wired;
// BSD-3-Clause) and MAME @ db241df3f0 src/mame/layout/{cambrp, qkracer, qkspeller}.lay (where the lights and the print
// lie; CC0-1.0) Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Tables for Vitrine's own
// machine, with the buttons laid out anew.

// Two teachers and a calculator.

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

// ---- QuizKid Racer ----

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

Outputs wire_quizkid_racer(const Pins& pins) { return {pins.walk, pins.s & 0x7Fu, unsigned{pins.walk} >> 3, 0}; }
std::uint32_t k_quizkid_racer(const Pins& pins, const Lines& lines) {
  return closed_on(lines, unsigned{pins.walk} >> 3, 5);
}
std::uint32_t f_quizkid_racer(const Pins& /*pins*/, const Lines& /*lines*/, std::uint32_t f) { return f & 1u; }

MmGame make_quizkid_racer() {
  MmGame made;
  Game& game = made.game;
  game.id = "qkracer";
  game.name = "QuizKid Racer";
  game.maker = "National Semiconductor";
  game.clock_hz = 220'000;
  game.cycles = 4;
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
  made.program = {"mm4799_c_duz", "809e902a11e23bed010ac795ab8dc50e5c1869dc"};
  made.figures = {"mm5799_qkracer_output.pla", "e3321d5cc4ecef363df7ef94f47e860c7a6d8c7e"};
  made.options = {.twelve_digits = true, .lb_10 = 5};
  made.walker = true;
  made.wire = wire_quizkid_racer;
  made.k = k_quizkid_racer;
  made.f = f_quizkid_racer;
  return made;
}

// ---- QuizKid Speller ----

constexpr Print kQuizkidSpellerPrints[] = {
    {P::Box, -3, -3, 66, 21, {30, 6, 8}},
};
constexpr Lamp kQuizkidSpellerLamps[] = {
    {1, 0, L::Digit, 20, 0, 10, 15},
    {0, 0, L::Digit, 30, 0, 10, 15},
    {2, 8, L::Disc, 47, 3, 9, 9},
};
constexpr Lamp kQuizkidSpellerLamps2[] = {
    {3, 8, L::Disc, 4, 3, 9, 9},
};
constexpr Scale kQuizkidSpellerScale{5, 110, 44};

Outputs wire_quizkid_speller(const Pins& pins) {
  return {((pins.f << 1) & 0x0Cu) | (pins.digits & 3u), (pins.s & 0x7Fu) | 0x100u * ((pins.s & 0x7F) != 0 ? 1u : 0u),
          pins.s, 0};
}
std::uint32_t k_quizkid_speller(const Pins& pins, const Lines& lines) { return closed_on(lines, pins.s, 8); }
std::uint32_t f_quizkid_speller(const Pins& /*pins*/, const Lines& lines, std::uint32_t f) {
  return (lines[8] & 2) != 0 ? f : (f & ~1u) | (lines[8] & 1);
}

MmGame make_quizkid_speller() {
  MmGame made;
  Game& game = made.game;
  game.id = "qkspeller";
  game.name = "QuizKid Speller";
  game.maker = "National Semiconductor";
  game.clock_hz = 220'000;
  game.cycles = 4;
  game.grids = 4;
  game.share = 6;
  game.width = 520;
  game.height = 640;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface,
              {{60, 132, 196}, {"QUIZKID SPELLER", {260, 160}, 20}, kQuizkidSpellerScale, kQuizkidSpellerPrints});
  };
  add_lamps(game.lights, kQuizkidSpellerLamps, kQuizkidSpellerScale);
  add_lamps(game.lights, kQuizkidSpellerLamps2, kQuizkidSpellerScale, {60, 240, 80});
  game.buttons = {
      key("Letter A", "A", 3, 1, 30, 206, 66, 56, "A"),
      key("Letter B", "B", 3, 2, 108, 206, 66, 56, "B"),
      key("Letter C", "C", 3, 4, 186, 206, 66, 56, "C"),
      key("Letter D", "D", 3, 8, 264, 206, 66, 56, "D"),
      key("Letter E", "E", 2, 1, 342, 206, 66, 56, "E"),
      key("Letter F", "F", 2, 2, 420, 206, 66, 56, "F"),
      key("Letter G", "G", 2, 4, 30, 276, 66, 56, "G"),
      key("Letter H", "H", 2, 8, 108, 276, 66, 56, "H"),
      key("Letter I", "I", 1, 1, 186, 276, 66, 56, "I"),
      key("Letter J", "J", 1, 2, 264, 276, 66, 56, "J"),
      key("Letter K", "K", 1, 4, 342, 276, 66, 56, "K"),
      key("Letter L", "L", 1, 8, 420, 276, 66, 56, "L"),
      key("Letter M", "M", 0, 1, 30, 346, 66, 56, "M"),
      key("Letter N", "N", 0, 2, 108, 346, 66, 56, "N"),
      key("Letter O", "O", 0, 4, 186, 346, 66, 56, "O"),
      key("Letter P", "P", 0, 8, 264, 346, 66, 56, "P"),
      key("Letter Q", "Q", 6, 1, 342, 346, 66, 56, "Q"),
      key("Letter R", "R", 6, 2, 420, 346, 66, 56, "R"),
      key("Letter S", "S", 6, 4, 30, 416, 66, 56, "S"),
      key("Letter T", "T", 6, 8, 108, 416, 66, 56, "T"),
      key("Letter U", "U", 5, 1, 186, 416, 66, 56, "U"),
      key("Letter V", "V", 5, 2, 264, 416, 66, 56, "V"),
      key("Letter W", "W", 5, 4, 342, 416, 66, 56, "W"),
      key("Letter X", "X", 5, 8, 420, 416, 66, 56, "X"),
      key("Letter Y", "Y", 4, 1, 30, 486, 66, 56, "Y"),
      key("Letter Z", "Z", 4, 2, 108, 486, 66, 56, "Z"),
      key("Erase", "Delete, Pad1 B", 4, 8, 186, 486, 66, 56, "Erase", {198, 44, 38}, kWhite),
      key("Start", "1, Pad1 Start", 7, 1, 264, 486, 66, 56, "Start", {60, 150, 72}, kWhite),
      key("Next", "Return, Pad1 A", 7, 8, 342, 486, 144, 56, "Next", {52, 98, 186}, kWhite),
  };
  game.switches = {
      slide("Mode Switch", "Tab, Pad1 Back", "Mode", {{"Spell", 8, 0}, {"Learn", 8, 2}, {"Game", 8, 1}}, 190, 590, 140,
            16),
  };
  made.program = {"mm4799_c_ndf", "78eb79dcc414ed2a955450ffb3be431ecc2edb0c"};
  made.do3_low = true;
  made.wire = wire_quizkid_speller;
  made.k = k_quizkid_speller;
  made.f = f_quizkid_speller;
  return made;
}

// ---- Cambridge Programmable ----

constexpr Print kCambridgeProgrammablePrints[] = {
    {P::Box, -4, -4, 98.5, 23, {30, 6, 8}},
};
constexpr Lamp kCambridgeProgrammableLamps[] = {
    {0, 0, L::DigitAndPoint, 0, 0, 10, 15},  {1, 0, L::DigitAndPoint, 10, 0, 10, 15},
    {2, 0, L::DigitAndPoint, 20, 0, 10, 15}, {3, 0, L::DigitAndPoint, 30, 0, 10, 15},
    {4, 0, L::DigitAndPoint, 40, 0, 10, 15}, {5, 0, L::DigitAndPoint, 50, 0, 10, 15},
    {6, 0, L::DigitAndPoint, 60, 0, 10, 15}, {7, 0, L::DigitAndPoint, 70, 0, 10, 15},
    {8, 0, L::DigitAndPoint, 80, 0, 10, 15},
};
constexpr Scale kCambridgeProgrammableScale{3.9, 44, 50};

Outputs wire_cambridge_programmable(const Pins& pins) { return {pins.walk, pins.s, unsigned{pins.walk} >> 2, 0}; }
std::uint32_t k_cambridge_programmable(const Pins& pins, const Lines& lines) {
  return closed_on(lines, unsigned{pins.walk} >> 2, 6);
}
std::uint32_t f_cambridge_programmable(const Pins& pins, const Lines& lines, std::uint32_t f) {
  return (f & ~2u) | ((closed_on(lines, unsigned{pins.walk} >> 2, 6) & 4) == 0 ? 2u : 0u);
}

MmGame make_cambridge_programmable() {
  MmGame made;
  Game& game = made.game;
  game.id = "cambrp";
  game.name = "Cambridge Programmable";
  game.maker = "Sinclair Radionics";
  game.clock_hz = 200'000;
  game.cycles = 4;
  game.grids = 9;
  game.share = 10;
  game.width = 440;
  game.height = 740;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{28, 28, 32},
                        {"SINCLAIR CAMBRIDGE PROGRAMMABLE", {220, 148}, 10},
                        kCambridgeProgrammableScale,
                        kCambridgeProgrammablePrints});
  };
  add_lamps(game.lights, kCambridgeProgrammableLamps, kCambridgeProgrammableScale);
  game.buttons = {
      key("Shift", "S, Pad1 Back", 0, 8, 28, 186, 88, 86, "^ V", {198, 44, 38}, kWhite),
      key("Clear", "C, Delete, Pad1 B", 1, 8, 127, 186, 88, 86, "C/CE\nSTEP", {198, 44, 38}, kWhite),
      key("Run", "R, Pad1 X", 2, 8, 226, 186, 88, 86, "RUN\nLEARN", {198, 44, 38}, kWhite),
      key("Divide", "/, Keypad /, Pad1 RStickLeft", 2, 4, 325, 186, 88, 86, "/\n1/x G", {150, 152, 156}),
      key("Key 7", "7, Keypad 7, Pad1 LB", 1, 2, 28, 292, 88, 86, "7\nsin asin"),
      key("Key 8", "8, Keypad 8, Pad1 Up", 2, 2, 127, 292, 88, 86, "8\ncos acos"),
      key("Key 9", "9, Keypad 9, Pad1 RB", 3, 2, 226, 292, 88, 86, "9\ntan atan"),
      key("Times", "X, Keypad *, Pad1 RStickRight", 4, 4, 325, 292, 88, 86, "x\nx2 .", {150, 152, 156}),
      key("Key 4", "4, Keypad 4, Pad1 Left", 4, 1, 28, 398, 88, 86, "4\nln ex"),
      key("Key 5", "5, Keypad 5, Pad1 A", 5, 1, 127, 398, 88, 86, "5\nrcl MEx"),
      key("Key 6", "6, Keypad 6, Pad1 Right", 0, 2, 226, 398, 88, 86, "6\n( ) R>D"),
      key("Minus", "-, Keypad -, Pad1 RStickDown", 1, 4, 325, 398, 88, 86, "-\n-x F", {150, 152, 156}),
      key("Key 1", "1, Keypad 1, Pad1 LT", 1, 1, 28, 504, 88, 86, "1\nroot gin"),
      key("Key 2", "2, Keypad 2, Pad1 Down", 2, 1, 127, 504, 88, 86, "2\nsto goto"),
      key("Key 3", "3, Keypad 3, Pad1 RT", 3, 1, 226, 504, 88, 86, "3\n# D>R"),
      key("Plus", "=, Keypad Plus, Pad1 RStickUp", 3, 4, 325, 504, 88, 86, "+\n2x E", {150, 152, 156}),
      key("Key 0", "0, Keypad 0, Pad1 Y", 0, 1, 28, 610, 88, 86, "0\nstop"),
      key("Point", "., Keypad .", 4, 2, 127, 610, 88, 86, "./EE\n_ A"),
      key("Enter", "Return, Keypad Enter, Pad1 Start", 0, 4, 325, 610, 88, 86, "=\n-", {150, 152, 156}),
  };
  made.program = {"mm5799nbp_n", "04b7bf24e994cd453584d233405621f8110feded"};
  made.figures = {"mm5799_cambrp_output.pla", "acd77c066a7b7d18c3ea10f137a45ab83d1c53e1"};
  made.options = {.twelve_digits = true, .lb_10 = 4};
  made.walker = true;
  made.wire = wire_cambridge_programmable;
  made.k = k_cambridge_programmable;
  made.f = f_cambridge_programmable;
  return made;
}

} // namespace

std::vector<const MmGame*> desk_games() {
  static const MmGame kQuizkidRacer = make_quizkid_racer();
  static const MmGame kQuizkidSpeller = make_quizkid_speller();
  static const MmGame kCambridgeProgrammable = make_cambridge_programmable();
  return {&kQuizkidRacer, &kQuizkidSpeller, &kCambridgeProgrammable};
}

} // namespace vitrine::cores::mm5799
