// SPDX-License-Identifier: BSD-3-Clause AND CC0-1.0 AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/hh_mn1400.cpp (how the lights, buttons and loudspeakers are wired;
// BSD-3-Clause) and MAME @ db241df3f0 src/mame/layout/{compperf, tmbaskb}.lay (where the lights and the print lie;
// CC0-1.0) Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Tables for Vitrine's own machine,
// with the buttons laid out anew.

// Lakeside's Computer Perfection, Tomy's Basketball, and the Scrabble Lexor with Matsushita's chip.

#include "cores/mn1400/games.h"

#include "cores/handhelds/faces.h"
#include "cores/handhelds/scrabble_lexor.h"
#include "cores/handhelds/shapes.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::mn1400 {
namespace {

using namespace handhelds;
using Outputs = Game::Outputs;
using P = Print::Shape;
using L = Lamp::Shape;

// The ten lines that Computer Perfection has a light and a button on.
[[nodiscard]] std::uint32_t lights(const Pins& pins) {
  return (pins.c & 0x3E0u) | ((std::uint32_t{pins.d} & 0x0F) << 1) | (pins.e & 1u);
}

// ---- Computer Perfection ----

constexpr Print kComputerPerfectionPrints[] = {
    {P::Disc, 29, 29, 142, 142, {226, 228, 232}},    {P::Disc, 64, 64, 72, 72, {20, 20, 24}},
    {P::Disc, 75.05, 138.05, 19, 19, {24, 24, 28}},  {P::Text, 82.56, 138.77, 8, 5.2, {24, 24, 28}, "1"},
    {P::Disc, 50.05, 119.89, 19, 19, {24, 24, 28}},  {P::Text, 60.81, 122.97, 8, 5.2, {24, 24, 28}, "2"},
    {P::Disc, 40.5, 90.5, 19, 19, {24, 24, 28}},     {P::Text, 52.5, 97.4, 8, 5.2, {24, 24, 28}, "3"},
    {P::Disc, 50.05, 61.11, 19, 19, {24, 24, 28}},   {P::Text, 60.81, 71.83, 8, 5.2, {24, 24, 28}, "4"},
    {P::Disc, 75.05, 42.95, 19, 19, {24, 24, 28}},   {P::Text, 82.56, 56.03, 8, 5.2, {24, 24, 28}, "5"},
    {P::Disc, 105.95, 42.95, 19, 19, {24, 24, 28}},  {P::Text, 109.44, 56.03, 8, 5.2, {24, 24, 28}, "6"},
    {P::Disc, 130.95, 61.11, 19, 19, {24, 24, 28}},  {P::Text, 131.19, 71.83, 8, 5.2, {24, 24, 28}, "7"},
    {P::Disc, 140.5, 90.5, 19, 19, {24, 24, 28}},    {P::Text, 139.5, 97.4, 8, 5.2, {24, 24, 28}, "8"},
    {P::Disc, 130.95, 119.89, 19, 19, {24, 24, 28}}, {P::Text, 131.19, 122.97, 8, 5.2, {24, 24, 28}, "9"},
    {P::Disc, 105.95, 138.05, 19, 19, {24, 24, 28}}, {P::Text, 109.44, 138.77, 8, 5.2, {24, 24, 28}, "0"},
};
constexpr Lamp kComputerPerfectionLamps[] = {
    {0, 0, L::Disc, 80.55, 143.55, 8, 8},  {0, 1, L::Disc, 55.55, 125.39, 8, 8}, {0, 2, L::Disc, 46, 96, 8, 8},
    {0, 3, L::Disc, 55.55, 66.61, 8, 8},   {0, 4, L::Disc, 80.55, 48.45, 8, 8},  {0, 5, L::Disc, 111.45, 48.45, 8, 8},
    {0, 6, L::Disc, 136.45, 66.61, 8, 8},  {0, 7, L::Disc, 146, 96, 8, 8},       {0, 8, L::Disc, 136.45, 125.39, 8, 8},
    {0, 9, L::Disc, 111.45, 143.55, 8, 8},
};
constexpr Scale kComputerPerfectionScale{4.6, -128, -128};

Outputs wire_computer_perfection(const Pins& pins) {
  // E0, D0 to D3 and C5 to C9 are a light and a button each
  return {1, ~lights(pins) & 0x3FFu, 0, loud((pins.e & 4) != 0) - loud((pins.e & 8) != 0)};
}
Inputs read_computer_perfection(const Pins& pins, const Lines& lines) {
  return {lines[0], lines[1] | lines[2], lines[4] | ((lines[3] & lights(pins)) != 0 ? 1u : 0u)};
}

MnGame make_computer_perfection() {
  MnGame made;
  Game& game = made.game;
  game.id = "compperf";
  game.name = "Computer Perfection";
  game.maker = "Lakeside";
  game.clock_hz = 290'000;
  game.cycles = 3;
  game.grids = 1;
  game.share = 2;
  game.width = 664;
  game.height = 664;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(
        surface,
        {{60, 64, 72}, {"COMPUTER PERFECTION", {332, 226}, 10}, kComputerPerfectionScale, kComputerPerfectionPrints});
  };
  add_lamps(game.lights, kComputerPerfectionLamps, kComputerPerfectionScale);
  game.buttons = {
      bare("Button 1", "1, Pad1 Down", 3, 1, 214.93, 504.73, 92, 92),
      bare("Button 2", "2, Pad1 A", 3, 2, 99.93, 421.19, 92, 92),
      bare("Button 3", "3, Pad1 Left", 3, 4, 56, 286, 92, 92),
      bare("Button 4", "4, Pad1 X", 3, 8, 99.93, 150.81, 92, 92),
      bare("Button 5", "5, Pad1 LB", 3, 16, 214.93, 67.27, 92, 92),
      bare("Button 6", "6, Pad1 RB", 3, 32, 357.07, 67.27, 92, 92),
      bare("Button 7", "7, Pad1 Up", 3, 64, 472.07, 150.81, 92, 92),
      bare("Button 8", "8, Pad1 Y", 3, 128, 516, 286, 92, 92),
      bare("Button 9", "9, Pad1 Right", 3, 256, 472.07, 421.19, 92, 92),
      bare("Button 0", "0, Pad1 B", 3, 512, 357.07, 504.73, 92, 92),
      round_key("Set", "Return, Pad1 Start", 4, 2, 232, 252, 56, "Set", {60, 150, 72}, kWhite),
      round_key("Score", "Tab, Pad1 Back", 0, 8, 376, 252, 56, "Score", {198, 44, 38}, kWhite),
  };
  game.switches = {
      slide("Mode Switch", "M, Pad1 LStick", "Mode", {{"Test", 1, 1}, {"New", 1, 0}, {"Repeat", 1, 2}}, 204, 340, 124,
            16),
      slide("Skill Switch", "G, Pad1 LT", "Skill level", {{"1", 2, 0}, {"2", 2, 8}, {"3", 2, 4}}, 352, 340, 86, 16),
      slide("Game Select", "S, Pad1 RT", "Game", {{"1", 0, 1}, {"2", 0, 2}, {"3", 0, 4}, {"4", 0, 0}}, 282, 394, 100,
            16),
  };
  made.label = "mn1400ml";
  made.sha1 = "f6281bb5a5a7ffeead107681d68b66a4844e93ad";
  made.wire = wire_computer_perfection;
  made.read = read_computer_perfection;
  return made;
}

// ---- Basketball ----

constexpr Print kBasketballPrints[] = {
    {P::Box, 0, 38, 266, 176, {153, 89, 26}},
    {P::Box, 18, 56, 230, 140, {0, 0, 0}},
    {P::Box, 19, 99, 53, 54, {209, 209, 209}},
    {P::Box, 19, 101, 51, 50, {0, 0, 0}},
    {P::Box, 35, 103.5, 1, 45, {209, 209, 209}},
    {P::Box, 43, 103.5, 1, 45, {209, 209, 209}},
    {P::Box, 51, 103.5, 1, 45, {209, 209, 209}},
    {P::Box, 19, 107, 53, 38, {209, 209, 209}},
    {P::Box, 19, 109, 51, 34, {0, 0, 0}},
    {P::Disc, 21.5, 116.5, 10, 19, {209, 209, 209}},
    {P::Disc, 23, 118, 7, 16, {0, 0, 0}},
    {P::Disc, 52, 107, 38, 38, {209, 209, 209}},
    {P::Disc, 54, 109, 34, 34, {0, 0, 0}},
    {P::Box, 70, 108, 2, 36, {209, 209, 209}},
    {P::Box, 176, 99, 53, 54, {209, 209, 209}},
    {P::Box, 176, 101, 51, 50, {0, 0, 0}},
    {P::Box, 192, 103.5, 1, 45, {209, 209, 209}},
    {P::Box, 200, 103.5, 1, 45, {209, 209, 209}},
    {P::Box, 208, 103.5, 1, 45, {209, 209, 209}},
    {P::Box, 176, 107, 53, 38, {209, 209, 209}},
    {P::Box, 176, 109, 51, 34, {0, 0, 0}},
    {P::Disc, 178.5, 116.5, 10, 19, {209, 209, 209}},
    {P::Disc, 180, 118, 7, 16, {0, 0, 0}},
    {P::Disc, 209, 107, 38, 38, {209, 209, 209}},
    {P::Disc, 211, 109, 34, 34, {0, 0, 0}},
    {P::Box, 227, 108, 2, 36, {209, 209, 209}},
    {P::Disc, 114, 107, 38, 38, {209, 209, 209}},
    {P::Disc, 116, 109, 34, 34, {0, 0, 0}},
    {P::Box, 132, 57, 2, 138, {209, 209, 209}},
    {P::Disc, 124.5, 117.5, 17, 17, {209, 209, 209}},
    {P::Disc, 126.5, 119.5, 13, 13, {0, 0, 0}},
    {P::Box, 57, 83, 6, 6, {26, 64, 128}},
    {P::Box, 91, 77, 6, 6, {128, 38, 26}},
    {P::Box, 147, 77, 6, 6, {26, 64, 128}},
    {P::Box, 215, 77, 6, 6, {26, 64, 128}},
    {P::Box, 84.75, 134, 6, 6, {26, 64, 128}},
    {P::Box, 175.25, 112, 6, 6, {128, 38, 26}},
    {P::Box, 45, 169, 6, 6, {128, 38, 26}},
    {P::Box, 113, 169, 6, 6, {128, 38, 26}},
    {P::Box, 169, 169, 6, 6, {26, 64, 128}},
    {P::Box, 203, 163, 6, 6, {128, 38, 26}},
    {P::Disc, 64, 84.5, 3, 3, {209, 209, 209}},
    {P::Disc, 87, 78.5, 3, 3, {209, 209, 209}},
    {P::Disc, 154, 78.5, 3, 3, {209, 209, 209}},
    {P::Disc, 222, 78.5, 3, 3, {209, 209, 209}},
    {P::Disc, 91.75, 135.5, 3, 3, {209, 209, 209}},
    {P::Disc, 171.25, 113.5, 3, 3, {209, 209, 209}},
    {P::Disc, 41, 170.5, 3, 3, {209, 209, 209}},
    {P::Disc, 109, 170.5, 3, 3, {209, 209, 209}},
    {P::Disc, 176, 170.5, 3, 3, {209, 209, 209}},
    {P::Disc, 199, 164.5, 3, 3, {209, 209, 209}},
    {P::Box, 16, 54, 4, 144, {209, 209, 209}},
    {P::Box, 246, 54, 4, 144, {209, 209, 209}},
    {P::Box, 16, 54, 234, 4, {209, 209, 209}},
    {P::Box, 16, 194, 234, 4, {209, 209, 209}},
    {P::Box, 14, 52, 4, 148, {153, 89, 26}},
    {P::Box, 248, 52, 4, 148, {153, 89, 26}},
    {P::Box, 14, 52, 238, 4, {153, 89, 26}},
    {P::Box, 14, 196, 238, 4, {153, 89, 26}},
    {P::Box, 8, 113, 11, 26, {209, 209, 209}},
    {P::Box, 10, 115, 8, 22, {0, 0, 0}},
    {P::Box, 247, 113, 11, 26, {209, 209, 209}},
    {P::Box, 248, 115, 8, 22, {0, 0, 0}},
    {P::Box, 110.5, 9, 45, 43, {209, 209, 209}},
    {P::Box, 112.5, 11, 41, 39, {0, 0, 0}},
    {P::Box, 111.5, 39.5, 43, 2, {209, 209, 209}},
    {P::Box, 132, 40.5, 2, 10.5, {209, 209, 209}},
    {P::Box, 18, 208.5, 230, 4.5, {0, 0, 0}},
};
constexpr Lamp kBasketballLamps[] = {
    {2, 5, L::Disc, 130.25, 123.25, 5.5, 5.5}, {2, 4, L::Disc, 23.75, 123.25, 5.5, 5.5},
    {4, 5, L::Disc, 74, 126.25, 5.5, 5.5},     {5, 5, L::Disc, 85, 126.25, 5.5, 5.5},
    {2, 2, L::Disc, 107.62, 117.25, 5.5, 5.5}, {2, 0, L::Disc, 236.75, 123.25, 5.5, 5.5},
    {4, 6, L::Disc, 186.5, 120.25, 5.5, 5.5},  {5, 6, L::Disc, 175.5, 120.25, 5.5, 5.5},
    {2, 1, L::Disc, 152.88, 129.25, 5.5, 5.5}, {3, 5, L::Disc, 57.25, 91.25, 5.5, 5.5},
    {2, 7, L::Disc, 91.25, 85.25, 5.5, 5.5},   {5, 1, L::Disc, 102.25, 85.25, 5.5, 5.5},
    {3, 2, L::Disc, 136.25, 85.25, 5.5, 5.5},  {4, 2, L::Disc, 147.25, 85.25, 5.5, 5.5},
    {3, 0, L::Disc, 181.25, 85.25, 5.5, 5.5},  {3, 3, L::Disc, 215.25, 85.25, 5.5, 5.5},
    {4, 3, L::Disc, 233.25, 101.25, 5.5, 5.5}, {3, 6, L::Disc, 203.25, 155.25, 5.5, 5.5},
    {2, 3, L::Disc, 169.25, 161.25, 5.5, 5.5}, {5, 2, L::Disc, 158.25, 161.25, 5.5, 5.5},
    {3, 1, L::Disc, 124.25, 161.25, 5.5, 5.5}, {4, 1, L::Disc, 113.25, 161.25, 5.5, 5.5},
    {3, 4, L::Disc, 79.25, 161.25, 5.5, 5.5},  {3, 7, L::Disc, 45.25, 161.25, 5.5, 5.5},
    {4, 7, L::Disc, 27.25, 145.25, 5.5, 5.5},  {5, 7, L::Disc, 11.25, 123.25, 5.5, 5.5},
    {5, 3, L::Disc, 249.25, 123.25, 5.5, 5.5}, {0, 7, L::Disc, 120, 43, 5.5, 5.5},
    {1, 7, L::Disc, 140.5, 43, 5.5, 5.5},      {1, 0, L::Digit, 114.5, 14.25, 17, 22},
    {0, 0, L::Digit, 134.5, 14.25, 17, 22},
};
constexpr Scale kBasketballScale{2.9, 20, 20};

Outputs wire_basketball(const Pins& pins) {
  const std::uint32_t grids = ((std::uint32_t{pins.c} >> 1) & 0x30) | (pins.c & 0x0Fu);
  // E3 to E0 and D3 to D0, on the segments 7 5 1 4 3 2 6 0
  const std::uint32_t both = (std::uint32_t{pins.e} << 4) | pins.d;
  constexpr std::array<int, 8> kFrom = {0, 6, 2, 3, 4, 1, 5, 7};
  std::uint32_t segments = 0;
  for (std::size_t segment = 0; segment < kFrom.size(); ++segment) {
    segments |= ((both >> kFrom[segment]) & 1u) << segment;
  }
  return {grids, segments, 0, loud((pins.c & 0x80) != 0)};
}
Inputs read_basketball(const Pins& pins, const Lines& lines) {
  return {0, ((pins.c & 8) != 0 ? lines[0] : 0) | ((pins.c & 0x20) != 0 ? lines[1] : 0) | lines[2],
          lines[3] | lines[4]};
}

MnGame make_basketball() {
  MnGame made;
  Game& game = made.game;
  game.id = "tmbaskb";
  game.name = "Basketball";
  game.maker = "Tomy";
  game.clock_hz = 290'000;
  game.cycles = 3;
  game.grids = 6;
  game.share = 6;
  game.width = 811;
  game.height = 790;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{52, 78, 128}, {"TOMY BASKETBALL", {170, 50}, 16}, kBasketballScale, kBasketballPrints});
  };
  add_lamps(game.lights, kBasketballLamps, kBasketballScale);
  game.buttons = {
      key("P1 Defense", "A, Pad1 X", 0, 8, 24, 670, 92, 60, "Defense", {52, 98, 186}, kWhite),
      key("P1 Shoot", "S, Space, Pad1 A", 0, 4, 126, 670, 92, 60, "Shoot", {198, 44, 38}, kWhite),
      key("P1 Pass", "D, Pad1 B", 0, 2, 228, 670, 92, 60, "Pass", {226, 190, 52}),
      key("Score Button", "Return, Pad1 Start", 2, 1, 355.5, 676, 100, 48, "Score"),
      key("P2 Pass", "J, Pad2 B", 1, 2, 491, 670, 92, 60, "Pass", {226, 190, 52}),
      key("P2 Shoot", "K, Pad2 A", 1, 4, 593, 670, 92, 60, "Shoot", {198, 44, 38}, kWhite),
      key("P2 Defense", "L, Pad2 X", 1, 8, 695, 670, 92, 60, "Defense", {52, 98, 186}, kWhite),
  };
  game.switches = {
      slide("Players Switch", "3, Pad1 Back", "Players", {{"1", 3, 1}, {"2", 3, 0}}, 295.5, 756, 70, 16),
      slide("Skill Switch", "G, Pad1 LT", "Skill level", {{"Pro 1", 4, 0}, {"Pro 2", 4, 2}}, 420, 756, 130, 16),
  };
  made.label = "tomy_basket_mn9008";
  made.sha1 = "17855397cf05963c1381191cd4731860b8e180a8";
  made.pins = {0x3EF, 0x0F, {1, 2, 3, 5, 0, 0, 0, 0}};
  made.wire = wire_basketball;
  made.read = read_basketball;
  return made;
}

// ---- Scrabble Lexor ----

Outputs wire_scrabble_lexor(const Pins& pins) {
  // C and the first two of E are the bars, low
  constexpr std::array<std::uint8_t, 14> kBars = {0, 1, 2, 3, 4, 5, 13, 9, 7, 11, 12, 6, 8, 10};
  const unsigned bars = ~(unsigned{pins.e} << 12 | pins.c);
  std::uint32_t segments = 0;
  for (std::size_t bar = 0; bar < kBars.size(); ++bar) {
    segments |= (bars >> kBars[bar] & 1u) << bar;
  }
  return {pins.d, segments, pins.d & 0x1Fu, loud((pins.e & 4) != 0) - loud((pins.e & 8) != 0)};
}
Inputs read_scrabble_lexor(const Pins& pins, const Lines& lines) {
  std::uint32_t down = 0;
  for (std::size_t line = 0; line < 5; ++line) {
    down |= (pins.d >> line & 1) != 0 ? lines[line] : 0u;
  }
  return {down, down >> 4, down >> 8};
}

MnGame make_scrabble_lexor() {
  MnGame made;
  made.game = scrabble_lexor("scrablexa", "Scrabble Lexor (MN1405)");
  made.game.clock_hz = 310'000;
  made.game.cycles = 3;
  made.label = "mn1405ms";
  made.sha1 = "b319cb0f0539e7516bb28f1182665b05b7dd16b1";
  made.model = devices::Mn1400Model::Mn1405;
  made.outputs_label = "mn1400_scrablexa_output.pla";
  made.outputs_sha1 = "cf19be34391dae0a8aacc7be53f2a3415fed3108";
  made.pins = {};
  made.wire = wire_scrabble_lexor;
  made.read = read_scrabble_lexor;
  return made;
}

} // namespace

std::span<const MnGame* const> games() {
  static const MnGame kComputerPerfection = make_computer_perfection();
  static const MnGame kBasketball = make_basketball();
  static const MnGame kScrabbleLexor = make_scrabble_lexor();
  static constexpr std::array<const MnGame*, 3> kGames = {&kComputerPerfection, &kBasketball, &kScrabbleLexor};
  return kGames;
}

} // namespace vitrine::cores::mn1400
