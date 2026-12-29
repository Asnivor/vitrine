// SPDX-License-Identifier: BSD-3-Clause AND CC0-1.0 AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/hh_tms1k.cpp (how the lights, buttons and loudspeakers are wired;
// BSD-3-Clause) and MAME @ db241df3f0 src/mame/layout/{tcfball, starwbc, lostreas, cnsector, elecdet, stopthief,
// arcmania, mbdtower}.lay (where the lights and the print lie; CC0-1.0) Modifications: Copyright (C) 2026 Vitrine
// contributors, GPL-3.0-or-later. Tables for Vitrine's own machine, with the buttons laid out anew.

// Games that take a board, a set of cards or a friend beside them, and one more football.

#include "cores/handhelds/faces.h"
#include "cores/handhelds/shapes.h"
#include "cores/tms1000/games/games.h"

#include <array>
#include <bit>
#include <cstddef>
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

// A button that also switches the game on or off.
[[nodiscard]] Button with_power(Button button, Power power) {
  button.power = power;
  return button;
}

// The bars a to g of a digit, from the outputs that light them.
[[nodiscard]] std::uint32_t bars(std::uint32_t outputs, const std::array<int, 7>& lines) {
  std::uint32_t segments = 0;
  for (std::size_t bar = 0; bar < lines.size(); ++bar) {
    segments |= ((outputs >> lines[bar]) & 1) << bar;
  }
  return segments;
}

// ---- Championship Football ----

constexpr Print kChampionshipFootballPrints[] = {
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
    {P::Box, -1, 53, 185, 54, {204, 204, 204}},
    {P::Box, 2, 55, 19, 50, {0, 0, 0}},
    {P::Box, 22, 55, 19, 50, {0, 0, 0}},
    {P::Box, 42, 55, 19, 50, {0, 0, 0}},
    {P::Box, 62, 55, 19, 50, {0, 0, 0}},
    {P::Box, 82, 55, 19, 50, {0, 0, 0}},
    {P::Box, 102, 55, 19, 50, {0, 0, 0}},
    {P::Box, 122, 55, 19, 50, {0, 0, 0}},
    {P::Box, 142, 55, 19, 50, {0, 0, 0}},
    {P::Box, 162, 55, 19, 50, {0, 0, 0}},
    {P::Box, 0, 71, 183, 1, {204, 204, 204}},
    {P::Box, 0, 88, 183, 1, {204, 204, 204}},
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
constexpr Lamp kChampionshipFootballLamps[] = {
    {6, 0, L::Digit, 21, 16, 12, 16},  {5, 0, L::Digit, 37, 16, 12, 16},
    {4, 0, L::Digit, 69, 16, 12, 16},  {3, 0, L::DigitAndPoint, 85, 16, 12, 16},
    {2, 0, L::Digit, 101, 16, 12, 16}, {1, 0, L::Digit, 133, 16, 12, 16},
    {0, 0, L::Digit, 149, 16, 12, 16}, {9, 7, L::Box, 7, 62, 9, 2},
    {8, 7, L::Box, 7, 79, 9, 2},       {7, 7, L::Box, 7, 96, 9, 2},
    {9, 6, L::Box, 27, 62, 9, 2},      {8, 6, L::Box, 27, 79, 9, 2},
    {7, 6, L::Box, 27, 96, 9, 2},      {9, 5, L::Box, 47, 62, 9, 2},
    {8, 5, L::Box, 47, 79, 9, 2},      {7, 5, L::Box, 47, 96, 9, 2},
    {9, 4, L::Box, 67, 62, 9, 2},      {8, 4, L::Box, 67, 79, 9, 2},
    {7, 4, L::Box, 67, 96, 9, 2},      {9, 3, L::Box, 87, 62, 9, 2},
    {8, 3, L::Box, 87, 79, 9, 2},      {7, 3, L::Box, 87, 96, 9, 2},
    {9, 2, L::Box, 107, 62, 9, 2},     {8, 2, L::Box, 107, 79, 9, 2},
    {7, 2, L::Box, 107, 96, 9, 2},     {9, 1, L::Box, 127, 62, 9, 2},
    {8, 1, L::Box, 127, 79, 9, 2},     {7, 1, L::Box, 127, 96, 9, 2},
    {9, 0, L::Box, 147, 62, 9, 2},     {8, 0, L::Box, 147, 79, 9, 2},
    {7, 0, L::Box, 147, 96, 9, 2},     {10, 2, L::Box, 167, 62, 9, 2},
    {10, 1, L::Box, 167, 79, 9, 2},    {10, 0, L::Box, 167, 96, 9, 2},
};
constexpr Scale kChampionshipFootballScale{4.3, 6, 22};

Game::Outputs wire_championship_football(std::uint32_t r, std::uint32_t o) {
  const std::uint32_t digits = (r & 0x200) != 0 ? r & 0x7F : 0;
  const std::uint32_t players = (r & 0x100) != 0 ? (r & 0x0F) << 7 : 0;
  return {digits | players, o & 0xFF, r & 0xE0, binary_speaker(r & 0x400)};
}

TiGame make_championship_football() {
  TiGame made;
  Game& game = made.game;
  game.id = "tcfball";
  game.name = "Championship Football";
  game.maker = "Tandy";
  game.clock_hz = 375'000;
  game.cycles = kPeriods;
  game.grids = 11;
  game.share = 13;
  game.width = 800;
  game.height = 720;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{26, 128, 51},
                        {"CHAMPIONSHIP FOOTBALL", {400, 510}, 20},
                        kChampionshipFootballScale,
                        kChampionshipFootballPrints});
  };
  add_lamps(game.lights, kChampionshipFootballLamps, kChampionshipFootballScale);
  game.buttons = {
      key("P1 Up", "Up, Pad1 Up, Pad1 LStickUp", 5, 8, 592, 534, 88, 48, "^"),
      key("P1 Down", "Down, Pad1 Down, Pad1 LStickDown", 5, 4, 592, 638, 88, 48, "V"),
      key("P1 Left", "Left, Pad1 Left, Pad1 LStickLeft", 5, 2, 500, 586, 88, 48, "<"),
      key("P1 Right", "Right, Pad1 Right, Pad1 LStickRight", 5, 1, 684, 586, 88, 48, ">"),
      key("P1 Status", "Return, Pad1 Start", 6, 2, 24, 540, 110, 60, "Status"),
      key("P1 Score", "Tab, Pad1 Back", 6, 1, 24, 614, 110, 60, "Score"),
      key("P1 Pass", "Space, Pad1 A", 6, 4, 330, 540, 110, 60, "Pass", {198, 44, 38}, kWhite),
      key("Kick", "K, Pad1 B", 6, 8, 330, 614, 110, 60, "Kick", {198, 44, 38}, kWhite),
  };
  game.switches = {
      slide("Skill Switch", "2, Pad1 LT", "Skill level", {{"Col", 7, 0}, {"Pro", 7, 8}}, 180, 600, 100, 16),
  };
  made.chip = Model::Tms1100;
  made.program = {"mp1193", 2048, "bb6af47b42d989494f21475a73f072cddf58c99f"};
  made.output_array = {"tms1100_tcfball_output.pla", 365, "df0e706c552bf74123aa65e71b0c9b4d33cddb2b"};
  made.wire = wire_championship_football;
  return made;
}

// ---- Star Wars Electronic Battle Command ----

constexpr Print kElectronicBattleCommandPrints[] = {
    {P::Box, 3, 17, 10, 83, {178, 166, 13}},
    {P::Box, 4, 18, 8, 81, {0, 0, 0}},
    {P::Box, 17, 3, 83, 10, {178, 13, 26}},
    {P::Box, 18, 4, 81, 8, {0, 0, 0}},
    {P::Box, 3.5, 37.75, 9, 1, {178, 166, 13}},
    {P::Box, 3.5, 58, 9, 1, {178, 166, 13}},
    {P::Box, 3.5, 78.25, 9, 1, {178, 166, 13}},
    {P::Box, 37.75, 3.5, 1, 9, {178, 13, 26}},
    {P::Box, 58, 3.5, 1, 9, {178, 13, 26}},
    {P::Box, 78.25, 3.5, 1, 9, {178, 13, 26}},
    {P::Text, 4, 25, 8, 7, {178, 178, 178}, "A"},
    {P::Text, 4, 45, 8, 7, {178, 178, 178}, "B"},
    {P::Text, 4, 65, 8, 7, {178, 178, 178}, "C"},
    {P::Text, 4, 85, 8, 7, {178, 178, 178}, "D"},
    {P::Text, 24.5, 4.5, 8, 7, {178, 178, 178}, "1"},
    {P::Text, 44.5, 4.5, 8, 7, {178, 178, 178}, "2"},
    {P::Text, 64.5, 4.5, 8, 7, {178, 178, 178}, "3"},
    {P::Text, 84.5, 4.5, 8, 7, {178, 178, 178}, "4"},
    {P::Box, 17, 17, 83, 83, {178, 178, 178}},
    {P::Box, 105, 17, 55, 23, {178, 178, 178}},
    {P::Box, 106, 18, 53, 21, {0, 0, 0}},
    {P::Text, 106, 18.5, 53, 8, {178, 178, 178}, "ALERT"},
    {P::Box, 105, 43, 55, 23, {178, 178, 178}},
    {P::Box, 106, 44, 53, 21, {0, 0, 0}},
    {P::Text, 106, 45, 53, 7, {178, 178, 178}, "COMBAT"},
    {P::Box, 105, 69, 55, 31, {178, 178, 178}},
    {P::Box, 106, 70, 53, 29, {0, 0, 0}},
    {P::Text, 106, 71, 53, 7, {178, 178, 178}, "FORCE UNITS"},
    {P::Text, 106, 90.5, 53, 7, {178, 178, 178}, "PLAYERS"},
};
constexpr Lamp kElectronicBattleCommandLamps[] = {
    {2, 0, L::Disc, 20, 20, 17, 17},   {2, 1, L::Disc, 40, 20, 17, 17},        {2, 2, L::Disc, 60, 20, 17, 17},
    {2, 3, L::Disc, 80, 20, 17, 17},   {2, 4, L::Disc, 20, 40, 17, 17},        {2, 5, L::Disc, 40, 40, 17, 17},
    {2, 6, L::Disc, 60, 40, 17, 17},   {2, 7, L::Disc, 80, 40, 17, 17},        {4, 0, L::Disc, 20, 60, 17, 17},
    {4, 1, L::Disc, 40, 60, 17, 17},   {4, 2, L::Disc, 60, 60, 17, 17},        {4, 3, L::Disc, 80, 60, 17, 17},
    {4, 4, L::Disc, 20, 80, 17, 17},   {4, 5, L::Disc, 40, 80, 17, 17},        {4, 6, L::Disc, 60, 80, 17, 17},
    {4, 7, L::Disc, 80, 80, 17, 17},   {0, 5, L::Disc, 130.8, 30.5, 3.4, 3.4}, {0, 4, L::Disc, 130.8, 56.5, 3.4, 3.4},
    {6, 0, L::Digit, 126, 79.7, 6, 9}, {8, 0, L::Digit, 132, 79.7, 6, 9},
};
constexpr Scale kElectronicBattleCommandScale{4.4, 10, 8};

Game::Outputs wire_electronic_battle_command(std::uint32_t r, std::uint32_t o) {
  const std::uint32_t segments = ((o << 4) & 0xF0) | ((o >> 4) & 0x0F);
  return {r & 0x155, segments, r & 0xAB, binary_speaker(r & 0x200)};
}

TiGame make_electronic_battle_command() {
  TiGame made;
  Game& game = made.game;
  game.id = "starwbc";
  game.name = "Star Wars Electronic Battle Command";
  game.maker = "Kenner";
  game.clock_hz = 350'000;
  game.cycles = kPeriods;
  game.grids = 9;
  game.share = 6;
  game.width = 740;
  game.height = 860;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{28, 28, 32},
                        {"BATTLE COMMAND", {369, 464}, 16},
                        kElectronicBattleCommandScale,
                        kElectronicBattleCommandPrints});
  };
  add_lamps(game.lights, kElectronicBattleCommandLamps, kElectronicBattleCommandScale);
  game.buttons = {
      key("Magna Scan", "Q, Pad1 RStickLeft", 3, 1, 23.2, 498.4, 105.6, 92.4, "Magna", {226, 190, 52}),
      key("Enemy Scan", "W, Pad1 RStickRight", 3, 2, 137.6, 498.4, 105.6, 92.4, "Enemy", {226, 190, 52}),
      key("Evasive Maneuvers", "E, Pad1 RStick", 5, 1, 379.6, 498.4, 105.6, 92.4, "EM", {60, 150, 72}, kWhite),
      key("Battle Stations", "B, Pad1 Y", 5, 8, 494, 498.4, 105.6, 92.4, "BS", {60, 150, 72}, kWhite),
      key("Screen Up", "S, Pad1 LStick", 3, 8, 608.4, 498.4, 105.6, 92.4, "Scr", {60, 150, 72}, kWhite),
      key("Basic Game", "1, Pad1 LB", 0, 1, 23.2, 612.8, 105.6, 92.4, "Basic", {52, 98, 186}, kWhite),
      key("Intermediate Game", "2, Pad1 RB", 0, 2, 137.6, 612.8, 105.6, 92.4, "Inter", {52, 98, 186}, kWhite),
      key("Advanced Game", "3, Pad1 LT", 0, 4, 23.2, 714, 105.6, 92.4, "Adv", {52, 98, 186}, kWhite),
      key("Player Number", "P, Pad1 Back", 0, 8, 137.6, 714, 105.6, 92.4, "P#", {52, 98, 186}, kWhite),
      key("Start Turn", "Return, Pad1 Start", 1, 1, 265.2, 612.8, 105.6, 92.4, "Start\nTurn", {198, 44, 38}, kWhite),
      key("End Turn", "Delete, Pad1 B", 1, 8, 379.6, 612.8, 105.6, 92.4, "End\nTurn", {198, 44, 38}, kWhite),
      key("Move", "M, Pad1 X", 5, 2, 494, 612.8, 105.6, 92.4, "Move", {198, 44, 38}, kWhite),
      key("Fire", "Space, F, Pad1 A", 5, 4, 608.4, 612.8, 105.6, 92.4, "Fire", {198, 44, 38}, kWhite),
      key("Left", "Left, Pad1 Left, Pad1 LStickLeft", 7, 1, 265.2, 714, 105.6, 92.4, "<", {198, 44, 38}, kWhite),
      key("Up", "Up, Pad1 Up, Pad1 LStickUp", 7, 2, 379.6, 714, 105.6, 92.4, "^", {198, 44, 38}, kWhite),
      key("Right", "Right, Pad1 Right, Pad1 LStickRight", 7, 8, 494, 714, 105.6, 92.4, ">", {198, 44, 38}, kWhite),
      key("Down", "Down, Pad1 Down, Pad1 LStickDown", 7, 4, 608.4, 714, 105.6, 92.4, "V", {198, 44, 38}, kWhite),
  };
  made.chip = Model::Tms1100;
  made.program = {"mp3438a", 2048, "d1f39c69a543c128023ba11cc6228bacdfab04de"};
  made.output_array = {"tms1100_starwbc_output.pla", 365, "06b60b207540e9b726439141acadea9aba718013"};
  made.wire = wire_electronic_battle_command;
  return made;
}

// ---- Lost Treasure ----

constexpr Print kLostTreasurePrints[] = {
    {P::Text, 2.5, 4, 2, 0.5, {10, 26, 51}, "12"},
    {P::Text, 2.5, 4.7, 2, 0.5, {10, 26, 51}, "11"},
    {P::Text, 2.5, 6, 2, 0.5, {10, 26, 51}, "10"},
    {P::Text, 2.5, 6.7, 2, 0.5, {10, 26, 51}, "9"},
    {P::Text, 2.5, 8, 2, 0.5, {10, 26, 51}, "8"},
    {P::Text, 2.5, 8.7, 2, 0.5, {10, 26, 51}, "7"},
    {P::Text, 2.5, 10, 2, 0.5, {10, 26, 51}, "6"},
    {P::Text, 2.5, 10.7, 2, 0.5, {10, 26, 51}, "5"},
    {P::Text, 2.5, 12, 2, 0.5, {10, 26, 51}, "4"},
    {P::Text, 2.5, 12.7, 2, 0.5, {10, 26, 51}, "3"},
    {P::Text, 2.5, 14, 2, 0.5, {10, 26, 51}, "2"},
    {P::Text, 2.5, 14.7, 2, 0.5, {10, 26, 51}, "1"},
    {P::Text, 1.5, 15.7, 4, 0.5, {10, 26, 51}, "AIR"},
    {P::Text, 4.4, 4.35, 3, 0.5, {10, 26, 51}, "350"},
    {P::Text, 4.4, 6.35, 3, 0.5, {10, 26, 51}, "300"},
    {P::Text, 4.4, 8.35, 3, 0.5, {10, 26, 51}, "250"},
    {P::Text, 4.4, 10.35, 3, 0.5, {10, 26, 51}, "200"},
    {P::Text, 4.4, 12.35, 3, 0.5, {10, 26, 51}, "150"},
    {P::Text, 4.4, 14.35, 3, 0.5, {10, 26, 51}, "100"},
    {P::Text, 4.4, 15.7, 3, 0.5, {10, 26, 51}, "$$"},
    {P::Box, 3.1, 4.57, 0.77, 0.06, {10, 26, 51}},
    {P::Box, 3.1, 6.57, 0.77, 0.06, {10, 26, 51}},
    {P::Box, 3.1, 8.57, 0.77, 0.06, {10, 26, 51}},
    {P::Box, 3.1, 10.57, 0.77, 0.06, {10, 26, 51}},
    {P::Box, 3.1, 12.57, 0.77, 0.06, {10, 26, 51}},
    {P::Box, 3.1, 14.57, 0.77, 0.06, {10, 26, 51}},
    {P::Box, 7.1, 0, 11, 12.1, {10, 26, 51}},
    {P::Box, 7.3, 1.2, 10.6, 10.7, {26, 64, 128}},
    {P::Box, 7.5, 1.4, 10.2, 10.3, {10, 26, 51}},
    {P::Box, 11.1, 13.1, 3, 0.2, {10, 26, 51}},
    {P::Box, 11.1, 14.3, 3, 0.2, {10, 26, 51}},
    {P::Box, 11.1, 15.5, 3, 0.2, {10, 26, 51}},
    {P::Disc, 8.1, 2.1, 9, 9, {204, 230, 255}},
    {P::Disc, 8.5, 2.5, 8.2, 8.2, {0, 191, 255}},
    {P::Text, 12, 2.7, 1.2, 1.2, {255, 255, 255}, "N"},
    {P::Text, 12, 9.3, 1.2, 1.2, {255, 255, 255}, "S"},
    {P::Text, 8.8, 6, 1.2, 1.2, {255, 255, 255}, "W"},
    {P::Text, 15.2, 6, 1.2, 1.2, {255, 255, 255}, "E"},
    {P::Box, 23.15, 0, 11, 12.1, {10, 26, 51}},
    {P::Box, 23.35, 1.2, 10.6, 10.7, {26, 64, 128}},
    {P::Box, 23.55, 1.4, 10.2, 10.3, {10, 26, 51}},
    {P::Text, 22.65, 13.1, 12, 1.2, {10, 26, 51}, "ELECTRONIC"},
    {P::Text, 22.65, 14.3, 12, 1.2, {10, 26, 51}, "DIVE-CONTROL CENTER"},
    {P::Box, 24.15, 2.1, 9, 9, {5, 8, 13}},
    {P::Box, 19.1, 3.8, 3.05, 11.6, {5, 8, 13}},
    {P::Box, 35.15, 3.8, 3.05, 11.6, {5, 8, 13}},
    {P::Box, 35.35, 4, 2.65, 2.65, {153, 217, 255}},
    {P::Box, 35.35, 6.85, 2.65, 2.65, {153, 217, 255}},
    {P::Box, -2, -2, 4.1, 21, {0, 0, 0}},
    {P::Box, 39.3, -2, 4, 21, {0, 0, 0}},
};
constexpr Lamp kLostTreasureLamps[] = {
    {0, 5, L::Disc, 4.12, 4.12, 0.96, 0.96},   {0, 4, L::Disc, 4.12, 6.12, 0.96, 0.96},
    {0, 3, L::Disc, 4.12, 8.12, 0.96, 0.96},   {0, 2, L::Disc, 4.12, 10.12, 0.96, 0.96},
    {0, 1, L::Disc, 4.12, 12.12, 0.96, 0.96},  {0, 0, L::Disc, 4.12, 14.12, 0.96, 0.96},
    {0, 6, L::Disc, 12.12, 4.12, 0.96, 0.96},  {0, 7, L::Disc, 12.12, 8.12, 0.96, 0.96},
    {0, 8, L::Disc, 10.12, 6.12, 0.96, 0.96},  {0, 9, L::Disc, 14.12, 6.12, 0.96, 0.96},
    {0, 10, L::Disc, 12.12, 6.12, 0.96, 0.96},
};
constexpr Scale kLostTreasureScale{21, -13, 2};

Game::Outputs wire_lost_treasure(std::uint32_t r, std::uint32_t o) {
  // O4 to O7 drive the loudspeaker through 330, 220, 180 and 68 ohms
  constexpr std::array<int, 4> kSteps = {6, 10, 12, 32};
  int level = 0;
  for (std::size_t line = 0; line < kSteps.size(); ++line) {
    level += ((o >> (line + 4)) & 1) != 0 ? kSteps[line] : 0;
  }
  return {1, r & 0x7FF, o & 0x0F, level};
}

TiGame make_lost_treasure() {
  TiGame made;
  Game& game = made.game;
  game.id = "lostreas";
  game.name = "Lost Treasure";
  game.maker = "Parker Brothers";
  game.clock_hz = 425'000;
  game.cycles = kPeriods;
  game.grids = 1;
  game.share = 1;
  game.width = 800;
  game.height = 360;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{26, 64, 128}, {}, kLostTreasureScale, kLostTreasurePrints});
  };
  add_lamps(game.lights, kLostTreasureLamps, kLostTreasureScale);
  game.buttons = {
      key("Key 1", "1, Keypad 1, Pad1 LT", 0, 1, 498.4, 50.3, 57.3, 57.3, "1", {0, 191, 255}),
      key("Key 2", "2, Keypad 2, Pad1 Down", 0, 2, 559.9, 50.3, 57.3, 57.3, "2", {0, 191, 255}),
      key("Key 3", "3, Keypad 3, Pad1 RT", 0, 4, 621.6, 50.3, 57.3, 57.3, "3", {0, 191, 255}),
      key("Key 4", "4, Keypad 4, Pad1 Left", 0, 8, 498.4, 111.8, 57.3, 57.3, "4", {0, 191, 255}),
      key("Key 5", "5, Keypad 5, Pad1 A", 1, 1, 559.9, 111.8, 57.3, 57.3, "5", {0, 191, 255}),
      key("Key 6", "6, Keypad 6, Pad1 Right", 1, 2, 621.6, 111.8, 57.3, 57.3, "6", {0, 191, 255}),
      key("Key 7", "7, Keypad 7, Pad1 LB", 1, 4, 498.4, 173.6, 57.3, 57.3, "7", {0, 191, 255}),
      key("Key 8", "8, Keypad 8, Pad1 Up", 1, 8, 559.9, 173.6, 57.3, 57.3, "8", {0, 191, 255}),
      key("Key 9", "9, Keypad 9, Pad1 RB", 2, 1, 621.6, 173.6, 57.3, 57.3, "9", {0, 191, 255}),
      key("North-South Gold", "Q, Pad1 LStickUp", 3, 8, 392.3, 86, 55.6, 55.6, "N-S", {204, 153, 26}),
      key("East-West Gold", "W, Pad1 LStickRight", 3, 4, 392.3, 145.8, 55.6, 55.6, "E-W", {204, 153, 26}),
      key("North-South Silver", "E, Pad1 RStickUp", 3, 2, 392.3, 205.7, 55.6, 55.6, "N-S", {150, 150, 158}),
      key("East-West Silver", "R, Pad1 RStickRight", 3, 1, 392.3, 265.6, 55.6, 55.6, "E-W", {150, 150, 158}),
      key("Air", "A, Pad1 X", 2, 4, 729.4, 86, 55.6, 55.6, "Air", {204, 153, 26}),
      key("Go Up", "U, Pad1 Start", 2, 4, 729.4, 145.8, 55.6, 55.6, "Up", {204, 153, 26}),
      key("Value", "V, Pad1 Back", 2, 8, 729.4, 205.7, 55.6, 55.6, "$\nValue", {204, 153, 26}),
      key("Clear", "C, Delete, Pad1 B", 2, 2, 729.4, 265.6, 55.6, 55.6, "Clear", {204, 153, 26}),
  };
  made.chip = Model::Tms1100;
  made.program = {"m34038", 2048, "ebbaa8b2f909f4300887aa2dbdb7185eedc75d3f"};
  made.output_array = {"tms1100_lostreas_output.pla", 365, "d25974e6901eb10c52cdda12e6d4a13e26745e6f"};
  made.wire = wire_lost_treasure;
  return made;
}

// ---- Code Name: Sector ----

constexpr Print kCodenameSectorPrints[] = {
    {P::Box, 0, 4, 100, 1, {242, 242, 242}},
    {P::Box, 0, 12, 100, 1, {242, 242, 242}},
    {P::Box, 20, 4.5, 1, 40, {242, 242, 242}},
    {P::Box, 41, 4.5, 1, 40, {242, 242, 242}},
    {P::Box, 67, 4.5, 1, 8, {242, 242, 242}},
    {P::Box, 20.5, 36, 80, 1, {242, 242, 242}},
    {P::Box, 0, 44, 100, 1, {242, 242, 242}},
    {P::Box, 92, 0, 10, 49, {0, 0, 0}},
    {P::Text, 0, 5, 20, 7, {242, 242, 242}, "SHIP"},
    {P::Text, 21.5, 5, 19, 7, {242, 242, 242}, "SPEED"},
    {P::Text, 47, 5, 19, 7, {242, 242, 242}, "NORTH"},
    {P::Text, 69, 5, 19, 7, {242, 242, 242}, "EAST"},
    {P::Text, 21.5, 37, 19, 7, {242, 242, 242}, "DEPTH"},
    {P::Text, 57, 37, 20, 7, {242, 242, 242}, "RANGE"},
    {P::Box, -2, 50, 102, 6, {153, 178, 166}},
    {P::Box, -2, 55, 102, 86, {89, 5, 10}},
    {P::Box, 13.5, 65.5, 65, 65, {224, 217, 217}},
    {P::Box, 14.5, 66.5, 63, 63, {89, 5, 10}},
    {P::Box, 6, 61, 16, 10, {89, 5, 10}},
    {P::Box, 70, 61, 16, 10, {89, 5, 10}},
    {P::Box, 6, 125, 16, 10, {89, 5, 10}},
    {P::Box, 70, 125, 16, 10, {89, 5, 10}},
    {P::Text, 41, 72, 10, 10, {224, 217, 217}, "N"},
    {P::Text, 41, 114, 10, 10, {224, 217, 217}, "S"},
    {P::Text, 63, 93, 10, 10, {224, 217, 217}, "E"},
    {P::Text, 21, 93, 10, 10, {224, 217, 217}, "W"},
    {P::Box, 93, -1, 6, 143, {153, 178, 166}},
    {P::Box, 98, -1, 132, 143, {89, 5, 10}},
    {P::Text, 99, 11.75, 128, 10.5, {191, 186, 186}, "COMBAT INFORMATION CENTER"},
    {P::Box, 102, 28, 50, 18, {191, 186, 186}},
    {P::Box, 103, 29, 48, 16, {89, 5, 10}},
    {P::Box, 174, 28, 50, 18, {191, 186, 186}},
    {P::Box, 175, 29, 48, 16, {89, 5, 10}},
    {P::Box, 102, 49, 122, 44, {191, 186, 186}},
    {P::Box, 103, 51, 120, 41, {89, 5, 10}},
    {P::Box, 151, 49, 24, 27, {191, 186, 186}},
    {P::Box, 152, 48, 22, 27, {89, 5, 10}},
    {P::Box, 101, 47, 124, 3, {89, 5, 10}},
    {P::Box, 102, 97, 74, 33, {191, 186, 186}},
    {P::Box, 103, 98, 72, 31, {89, 5, 10}},
    {P::Box, 198, 97, 26, 33, {191, 186, 186}},
    {P::Box, 199, 98, 24, 31, {89, 5, 10}},
    {P::Text, 127, 32, 18, 5, {191, 186, 186}, "NEXT"},
    {P::Text, 127, 37, 18, 5, {191, 186, 186}, "SHIP"},
    {P::Text, 154, 43, 18, 5, {191, 186, 186}, "RECALL"},
    {P::Text, 181, 32, 18, 5, {191, 186, 186}, "MOVE"},
    {P::Text, 181, 37, 18, 5, {191, 186, 186}, "SHIP"},
    {P::Text, 106, 65, 18, 5, {191, 186, 186}, "LEFT"},
    {P::Text, 130, 65, 18, 5, {191, 186, 186}, "RIGHT"},
    {P::Text, 154, 62.5, 18, 5, {191, 186, 186}, "EVASIVE"},
    {P::Text, 154, 67.5, 18, 5, {191, 186, 186}, "SUB"},
    {P::Text, 178, 65, 18, 5, {191, 186, 186}, "SLOWER"},
    {P::Text, 202, 65, 18, 5, {191, 186, 186}, "FASTER"},
    {P::Text, 107, 70, 40, 8, {191, 186, 186}, "STEERING"},
    {P::Text, 179, 70, 40, 8, {191, 186, 186}, "SPEED"},
    {P::Text, 107, 80, 112, 8, {191, 186, 186}, "NAVIGATIONAL PROGRAMMING"},
    {P::Text, 106, 112, 18, 5, {191, 186, 186}, "RANGE"},
    {P::Text, 130, 112, 18, 5, {191, 186, 186}, "AIM"},
    {P::Text, 154, 112, 18, 5, {191, 186, 186}, "FIRE"},
    {P::Text, 178, 109.5, 18, 5, {191, 186, 186}, "SUB"},
    {P::Text, 178, 114.5, 18, 5, {191, 186, 186}, "FINDER"},
    {P::Text, 202, 112, 18, 5, {191, 186, 186}, "TEACH"},
    {P::Text, 202, 117, 18, 5, {191, 186, 186}, "MODE"},
    {P::Text, 107, 117, 64, 8, {191, 186, 186}, "SONAR CONTROL"},
};
constexpr Lamp kCodenameSectorLamps[] = {
    {5, 0, L::DigitAndPoint, 5, 17, 10, 15},
    {4, 0, L::DigitAndPoint, 26, 17, 10, 15},
    {3, 0, L::DigitAndPoint, 47, 17, 10, 15},
    {2, 0, L::DigitAndPoint, 57, 17, 10, 15},
    {1, 0, L::DigitAndPoint, 67, 17, 10, 15},
    {0, 0, L::DigitAndPoint, 77, 17, 10, 15},
    {6, 8, L::Disc, 42, 62, 8, 8},
    {7, 8, L::Disc, 42, 126, 8, 8},
    {8, 8, L::Disc, 74, 94, 8, 8},
    {9, 8, L::Disc, 10, 94, 8, 8},
};
constexpr Scale kCodenameSectorScale{3.4, 11.4, 8};

Game::Outputs wire_codename_sector(std::uint32_t r, std::uint32_t o) {
  // the lamps of the compass hang on their grid alone
  return {r & 0x3FF, (o & 0xFF) | 0x100, o & 0x1F, 0};
}

TiGame make_codename_sector() {
  TiGame made;
  Game& game = made.game;
  game.id = "cnsector";
  game.name = "Code Name: Sector";
  game.maker = "Parker Brothers";
  game.clock_hz = 250'000;
  game.cycles = kPeriods;
  game.grids = 10;
  game.share = 12;
  game.width = 800;
  game.height = 496;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{200, 198, 200}, {}, kCodenameSectorScale, kCodenameSectorPrints});
  };
  add_lamps(game.lights, kCodenameSectorLamps, kCodenameSectorScale);
  game.buttons = {
      key("Next Ship", "N, Pad1 LB", 0, 1, 375.2, 120.2, 54.4, 27.2, "", {226, 220, 222}),
      key("Recall", "R, Pad1 Back", 2, 1, 538.4, 120.2, 54.4, 27.2, "", {226, 220, 222}),
      key("Move Ship", "Return, Pad1 Start, M", 4, 1, 701.6, 120.2, 54.4, 27.2, "", {226, 220, 222}),
      key("Left", "Left, Pad1 Left, Pad1 LStickLeft", 0, 2, 375.2, 195, 54.4, 27.2, "", {226, 220, 222}),
      key("Right", "Right, Pad1 Right, Pad1 LStickRight", 1, 2, 456.8, 195, 54.4, 27.2, "", {226, 220, 222}),
      key("Evasive Sub", "E, Pad1 LT", 2, 2, 558.8, 201.8, 13.6, 13.6, "", {198, 44, 38}, kWhite),
      key("Slower", "Down, Pad1 Down", 3, 2, 620, 195, 54.4, 27.2, "", {226, 220, 222}),
      key("Faster", "Up, Pad1 Up", 4, 2, 701.6, 195, 54.4, 27.2, "", {226, 220, 222}),
      key("Range", "Z, Pad1 X", 0, 8, 375.2, 354.8, 54.4, 27.2, "", {226, 220, 222}),
      key("Aim Sonar", "X, Pad1 Y", 1, 8, 456.8, 354.8, 54.4, 27.2, "", {226, 220, 222}),
      key("Fire", "Space, F, Pad1 A", 2, 8, 538.4, 354.8, 54.4, 27.2, "", {226, 220, 222}),
      key("Sub Finder", "V, Pad1 RT", 3, 8, 640.4, 361.6, 13.6, 13.6, "", {198, 44, 38}, kWhite),
      key("Teach Mode", "T, Pad1 RB", 4, 8, 715.2, 354.8, 27.2, 27.2, "", {226, 220, 222}),
  };
  made.chip = Model::Tms0970;
  made.program = {"mp0905bnl_za0379", 1024, "b37fef86bb2bceaf0ac8bb3745b4702d17366914"};
  made.instruction_array = {"tms0970_common2_instr.pla", 782, "dfc280f6d0a5828d1bb14fcd59ac29caf2c2d981"};
  made.micro_array = {"tms0970_common3_micro.pla", 860, "2653766f9fd74d41d44013bb6f54c0973a6080c9"};
  made.output_array = {"tms0980_cnsector_output.pla", 352, "30c3c73cec194debdcb1dd01b4adfefaeddf9516"};
  made.segment_array = {"tms0980_common2_segment.pla", 157, "08bc4b597686a7aa8b2c9f43b85b62747ffd455b"};
  made.wire = wire_codename_sector;
  return made;
}

// ---- Electronic Detective ----

constexpr Print kElectronicDetectivePrints[] = {
    {P::Box, 6.7, 0.6, 16.6, 11.6, {204, 204, 204}},
    {P::Box, 10, 1, 10, 4, {0, 0, 0}},
    {P::Box, 10.5, 1.43, 9, 1, {0, 0, 0}},
    {P::Box, 6.7, 3, 16.6, 5, {204, 204, 204}},
    {P::Box, 10.45, 3, 12.85, 8, {0, 0, 0}},
    {P::Box, 6.7, 4, 16.6, 7.95, {204, 26, 13}},
    {P::Box, 10.55, 3, 12.75, 6, {204, 26, 13}},
    {P::Text, 8, 10.7, 0.4, 0.6, {3, 3, 3}, "1"},
    {P::Text, 8.5, 10.7, 6.4, 0.6, {3, 3, 3}, "\"I WAS ON THE WEST SIDE\""},
    {P::Text, 15.3, 10.7, 0.4, 0.6, {3, 3, 3}, "2"},
    {P::Text, 15.8, 10.7, 6.4, 0.6, {3, 3, 3}, "\"I WAS ON THE EAST SIDE\""},
    {P::Box, 11.45, 3, 11.85, 7.05, {0, 0, 0}},
    {P::Box, 11.55, 3, 11.75, 6.95, {217, 76, 13}},
    {P::Text, 11.8, 8.35, 0.4, 0.6, {3, 3, 3}, "3"},
    {P::Text, 12.3, 8.35, 2.8, 0.6, {3, 3, 3}, "\"I WAS"},
    {P::Text, 12.45, 8.95, 2.8, 0.6, {3, 3, 3}, "UPTOWN\""},
    {P::Text, 15.3, 8.35, 0.4, 0.6, {3, 3, 3}, "4"},
    {P::Text, 15.8, 8.35, 2.8, 0.6, {3, 3, 3}, "\"I WAS"},
    {P::Text, 15.95, 8.95, 2.8, 0.6, {3, 3, 3}, "MIDTOWN\""},
    {P::Text, 18.8, 8.35, 0.4, 0.6, {3, 3, 3}, "5"},
    {P::Text, 19.3, 8.35, 2.8, 0.6, {3, 3, 3}, "\"I WAS"},
    {P::Text, 19.45, 8.95, 2.8, 0.6, {3, 3, 3}, "DOWNTOWN\""},
    {P::Box, 12.45, 3, 10.85, 5.05, {0, 0, 0}},
    {P::Box, 13.55, 3, 9.75, 4.95, {217, 217, 26}},
    {P::Text, 13.8, 5.25, 8, 0.6, {3, 3, 3}, "\"I WAS AT THE.....\""},
    {P::Text, 14, 5.85, 0.4, 0.6, {3, 3, 3}, "A"},
    {P::Text, 14.5, 5.85, 3.1, 0.6, {3, 3, 3}, "ART SHOW"},
    {P::Text, 14, 6.45, 0.4, 0.6, {3, 3, 3}, "B"},
    {P::Text, 14.5, 6.45, 3.1, 0.6, {3, 3, 3}, "THEATRE"},
    {P::Text, 14, 7.05, 0.4, 0.6, {3, 3, 3}, "C"},
    {P::Text, 14.5, 7.05, 3.1, 0.6, {3, 3, 3}, "CARD PARTY"},
    {P::Text, 17.9, 5.85, 0.4, 0.6, {3, 3, 3}, "D"},
    {P::Text, 18.4, 5.85, 3.1, 0.6, {3, 3, 3}, "DOCKS"},
    {P::Text, 17.9, 6.45, 0.4, 0.6, {3, 3, 3}, "E"},
    {P::Text, 18.4, 6.45, 3.1, 0.6, {3, 3, 3}, "EMBASSY"},
    {P::Text, 17.9, 7.05, 0.4, 0.6, {3, 3, 3}, "F"},
    {P::Text, 18.4, 7.05, 3.1, 0.6, {3, 3, 3}, "FACTORY"},
    {P::Box, 14.45, 3, 8.85, 2.05, {0, 0, 0}},
    {P::Box, 14.55, 3, 8.75, 1.95, {235, 235, 237}},
    {P::Text, 15, 4, 8, 0.6, {3, 3, 3}, "\"I WAS WITH THESE SUSPECTS\""},
};
constexpr Lamp kElectronicDetectiveLamps[] = {
    {6, 0, L::Digit, 10.6, 1.43, 0.8, 1}, {5, 0, L::Digit, 11.6, 1.43, 0.8, 1}, {4, 0, L::Digit, 13.6, 1.43, 0.8, 1},
    {3, 0, L::Digit, 14.6, 1.43, 0.8, 1}, {2, 0, L::Digit, 15.6, 1.43, 0.8, 1}, {1, 0, L::Digit, 17.6, 1.43, 0.8, 1},
    {0, 0, L::Digit, 18.6, 1.43, 0.8, 1},
};
constexpr Scale kElectronicDetectiveScale{41, -255, 2};

Game::Outputs wire_electronic_detective(std::uint32_t r, std::uint32_t o) {
  constexpr std::uint32_t kAlways = 1u << kAlwaysRead;
  const std::uint32_t asked = (o & 3) | ((o >> 2) & 4) | ((o >> 3) & 8);
  const int level = (o & 0x80) != 0 ? std::popcount(r & 0x180) * Game::kSpeakerFull / 2 : 0;
  return {r & 0x7F, bars(o, {3, 6, 0, 4, 1, 2, 5}), asked | kAlways, level};
}

TiGame make_electronic_detective() {
  TiGame made;
  Game& game = made.game;
  game.id = "elecdet";
  game.name = "Electronic Detective";
  game.maker = "Ideal";
  game.clock_hz = 450'000;
  game.cycles = kPeriods;
  game.grids = 7;
  game.share = 9;
  game.width = 720;
  game.height = 850;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{214, 214, 212}, {}, kElectronicDetectiveScale, kElectronicDetectivePrints});
  };
  add_lamps(game.lights, kElectronicDetectiveLamps, kElectronicDetectiveScale);
  game.buttons = {
      key("Key 1", "1, Keypad 1, Pad1 LT", 3, 1, 60, 512, 116, 56, "1", {70, 110, 200}),
      key("Key 2", "2, Keypad 2, Pad1 Down", 3, 16, 190, 512, 116, 56, "2", {70, 110, 200}),
      key("Key 3", "3, Keypad 3, Pad1 RT", 3, 4, 320, 512, 116, 56, "3", {70, 110, 200}),
      key("Suspect", "S, Pad1 X", 3, 8, 470, 512, 190, 56, "Suspect", {70, 110, 200}),
      key("Key 4", "4, Keypad 4, Pad1 Left", 0, 1, 60, 578, 116, 56, "4", {70, 110, 200}),
      key("Key 5", "5, Keypad 5, Pad1 A", 0, 16, 190, 578, 116, 56, "5", {70, 110, 200}),
      key("Key 6", "6, Keypad 6, Pad1 Right", 0, 4, 320, 578, 116, 56, "6", {70, 110, 200}),
      key("Private Question", "Q, Pad1 Back", 0, 8, 470, 578, 190, 56, "Private\nQuestion", {70, 110, 200}),
      key("Key 7", "7, Keypad 7, Pad1 LB", 2, 1, 60, 644, 116, 56, "7", {70, 110, 200}),
      key("Key 8", "8, Keypad 8, Pad1 Up", 2, 16, 190, 644, 116, 56, "8", {70, 110, 200}),
      key("Key 9", "9, Keypad 9, Pad1 RB", 2, 4, 320, 644, 116, 56, "9", {70, 110, 200}),
      key("I Accuse", "A, Pad1 LStick", 2, 8, 470, 644, 190, 56, "I Accuse", {70, 110, 200}),
      key("Key 0", "0, Keypad 0, Pad1 Y", 1, 4, 320, 710, 116, 56, "0", {70, 110, 200}),
      key("Enter", "Return, E, Keypad Enter, Pad1 Start", 1, 8, 470, 710, 190, 56, "Enter", {70, 110, 200}),
      with_power(key("Power On", "F, Pad1 RStick", kAlwaysRead, 1, 60, 776, 116, 56, "On", {60, 150, 72}, kWhite),
                 Power::On),
      with_power(key("Power Off", "O", kAlwaysRead, 16, 190, 776, 116, 56, "Off", {198, 44, 38}, kWhite), Power::Off),
      key("End Turn", "Delete, Pad1 B", kAlwaysRead, 8, 470, 776, 190, 56, "End Turn", {70, 110, 200}),
  };
  made.chip = Model::Tms0980;
  made.program = {"mp6100a", 4096, "240bdb44b7d67d3b13ebf75851635ac4b4ca2bfd"};
  made.instruction_array = {"tms0980_common1_instr.pla", 1246, "2d127d98028ec8ec6ea10c179c25e447b14ba4d0"};
  made.micro_array = {"tms0980_common1_micro.pla", 1982, "d28ee59ded7f3b9dc3f0594a32a98391b6e9c961"};
  made.output_array = {"tms0980_elecdet_output.pla", 352, "e486802151a704c6273d4a8682c9c374d27d1e6d"};
  made.segment_array = {"tms0980_common1_segment.pla", 157, "72c56c58fde3fbb657d69647a9543b5f8fc74279"};
  made.wire = wire_electronic_detective;
  return made;
}

// ---- Stop Thief ----

constexpr Print kStopThiefPrints[] = {
    {P::Box, 9, 5, 82, 52, {204, 204, 204}},
    {P::Box, 10, 6, 80, 23, {0, 0, 0}},
    {P::Box, 10, 30, 80, 2, {0, 0, 0}},
    {P::Box, 10, 33, 80, 23, {0, 0, 0}},
    {P::Text, 0, 37, 100, 8, {204, 204, 204}, "ELECTRONIC"},
    {P::Text, 0, 44, 100, 8, {204, 204, 204}, "CRIME SCANNER"},
    {P::Text, 11, 11.5, 18, 5.5, {204, 204, 204}, "BLDG."},
    {P::Text, 11, 17.5, 18, 5.5, {204, 204, 204}, "STREET"},
    {P::Box, 12, 17.1, 15.6, 0.5, {204, 204, 204}},
    {P::Text, 70, 14.5, 18, 5.5, {204, 204, 204}, "LOC."},
};
constexpr Lamp kStopThiefLamps[] = {
    {2, 0, L::Digit, 30, 10, 10, 15},
    {1, 0, L::Digit, 50, 10, 10, 15},
    {0, 0, L::Digit, 60, 10, 10, 15},
};
constexpr Scale kStopThiefScale{3.8, 10, 4};

Game::Outputs wire_stop_thief(std::uint32_t r, std::uint32_t o) {
  constexpr std::uint32_t kAlways = 1u << kAlwaysRead;
  const std::uint32_t asked = (o & 1) | ((o >> 5) & 2);
  const int level = (o & 8) != 0 ? std::popcount(r & 0x1F8) * Game::kSpeakerFull / 6 : 0;
  return {r & 7, bars(o, {7, 6, 0, 4, 1, 2, 5}), asked | kAlways, level};
}

TiGame make_stop_thief() {
  TiGame made;
  Game& game = made.game;
  game.id = "stopthief";
  game.name = "Stop Thief";
  game.maker = "Parker Brothers";
  game.clock_hz = 425'000;
  game.cycles = kPeriods;
  game.grids = 3;
  game.share = 5;
  game.width = 400;
  game.height = 840;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) { draw_face(surface, {{40, 40, 46}, {}, kStopThiefScale, kStopThiefPrints}); };
  add_lamps(game.lights, kStopThiefLamps, kStopThiefScale);
  game.buttons = {
      key("Key 1", "1, Keypad 1, Pad1 LT", 1, 16, 44.2, 270, 95, 98.8, "1", {244, 170, 60}),
      key("Key 2", "2, Keypad 2, Pad1 Down", 0, 16, 152.5, 270, 95, 98.8, "2", {244, 170, 60}),
      with_power(key("Power Off", "O", kAlwaysRead, 16, 260.8, 270, 95, 98.8, "Off"), Power::Off),
      key("Key 3", "3, Keypad 3, Pad1 RT", 1, 1, 44.2, 382.1, 95, 98.8, "3", {232, 96, 50}),
      key("Key 4", "4, Keypad 4, Pad1 Left", 0, 1, 152.5, 382.1, 95, 98.8, "4", {232, 96, 50}),
      with_power(key("Power On", "F, Pad1 RStick", kAlwaysRead, 1, 260.8, 382.1, 95, 98.8, "On"), Power::On),
      key("Key 5", "5, Keypad 5, Pad1 A", 1, 2, 44.2, 494.2, 95, 98.8, "5", {206, 46, 90}),
      key("Key 6", "6, Keypad 6, Pad1 Right", 0, 2, 152.5, 494.2, 95, 98.8, "6", {206, 46, 90}),
      key("Tip", "T, Pad1 X", kAlwaysRead, 2, 260.8, 494.2, 95, 98.8, "T\nTip", {198, 44, 38}, kWhite),
      key("Key 7", "7, Keypad 7, Pad1 LB", 1, 4, 44.2, 606.3, 95, 98.8, "7", {150, 60, 140}),
      key("Key 8", "8, Keypad 8, Pad1 Up", 0, 4, 152.5, 606.3, 95, 98.8, "8", {150, 60, 140}),
      key("Arrest", "A, Pad1 B", kAlwaysRead, 4, 260.8, 606.3, 95, 98.8, "A\nArrest", {224, 118, 40}),
      key("Key 9", "9, Keypad 9, Pad1 RB", 1, 8, 44.2, 718.4, 95, 98.8, "9", {60, 150, 150}),
      key("Key 0", "0, Keypad 0, Pad1 Y", 0, 8, 152.5, 718.4, 95, 98.8, "0", {60, 150, 150}),
      key("Clue", "C, Return, Pad1 Start", kAlwaysRead, 8, 260.8, 718.4, 95, 98.8, "C\nClue", {226, 190, 52}),
  };
  made.chip = Model::Tms0980;
  made.program = {"mp6101b", 4096, "481f8653064c142fe5d9314b750bcd73797b92b2"};
  made.instruction_array = {"tms0980_common1_instr.pla", 1246, "2d127d98028ec8ec6ea10c179c25e447b14ba4d0"};
  made.micro_array = {"tms0980_common1_micro.pla", 1982, "d28ee59ded7f3b9dc3f0594a32a98391b6e9c961"};
  made.output_array = {"tms0980_stopthief_output.pla", 352, "dea6365f2e6b50a52f1a8f1d8417176b905d2bc9"};
  made.segment_array = {"tms0980_common1_segment.pla", 157, "72c56c58fde3fbb657d69647a9543b5f8fc74279"};
  made.wire = wire_stop_thief;
  return made;
}

// ---- Electronic Arcade Mania ----

constexpr Print kArcadeManiaPrints[] = {
    {P::Box, 0, 4.9, 18, 0.2, {64, 64, 64}},
    {P::Box, 0, 9.9, 18, 0.2, {64, 64, 64}},
    {P::Box, 5.9, 0, 0.2, 15, {64, 64, 64}},
    {P::Box, 11.9, 0, 0.2, 15, {64, 64, 64}},
};
constexpr Lamp kArcadeManiaLamps[] = {
    {0, 0, L::Disc, 1.6, 1.1, 2.8, 2.8},  {0, 1, L::Disc, 7.6, 1.1, 2.8, 2.8},  {0, 2, L::Disc, 13.6, 1.1, 2.8, 2.8},
    {0, 3, L::Disc, 1.6, 6.1, 2.8, 2.8},  {0, 4, L::Disc, 7.6, 6.1, 2.8, 2.8},  {0, 5, L::Disc, 13.6, 6.1, 2.8, 2.8},
    {0, 6, L::Disc, 1.6, 11.1, 2.8, 2.8}, {0, 7, L::Disc, 7.6, 11.1, 2.8, 2.8}, {0, 8, L::Disc, 13.6, 11.1, 2.8, 2.8},
};
constexpr Scale kArcadeManiaScale{22, 52, 10};

Game::Outputs wire_arcade_mania(std::uint32_t r, std::uint32_t o) {
  const std::uint32_t asked = ((o >> 3) & 3) | ((o >> 4) & 4);
  return {1, (r >> 1) & 0x1FF, asked, std::popcount(o & 7) * Game::kSpeakerFull / 3};
}

TiGame make_arcade_mania() {
  TiGame made;
  Game& game = made.game;
  game.id = "arcmania";
  game.name = "Electronic Arcade Mania";
  game.maker = "Milton Bradley";
  game.clock_hz = 250'000;
  game.cycles = kPeriods;
  game.grids = 1;
  game.share = 2;
  game.width = 500;
  game.height = 820;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{24, 24, 28}, {"ARCADE MANIA", {250, 374}, 18}, kArcadeManiaScale, kArcadeManiaPrints});
  };
  add_lamps(game.lights, kArcadeManiaLamps, kArcadeManiaScale, {255, 226, 60});
  game.buttons = {
      with_power(key("Orange 1", "1, Pad1 LB", 2, 1, 30, 406, 127.6, 110, "1", {224, 118, 40}), Power::On),
      with_power(key("Orange 2", "2, Pad1 Start", 2, 2, 186.2, 406, 127.6, 110, "2", {224, 118, 40}), Power::On),
      with_power(key("Orange 3", "3, Pad1 RB", 2, 4, 342.4, 406, 127.6, 110, "3", {224, 118, 40}), Power::On),
      key("Run Amuk", "Q, Pad1 X", 1, 1, 30, 544.6, 127.6, 110, "Run\nAmuk", {198, 44, 38}, kWhite),
      key("Upper Yellow", "W, Up, Pad1 Up", 1, 2, 186.2, 544.6, 127.6, 110, "", {226, 190, 52}),
      key("Sneak Attack", "E, Pad1 B", 1, 4, 342.4, 544.6, 127.6, 110, "Sneak\nAttack", {52, 98, 186}, kWhite),
      key("Alien Raiders", "A, Pad1 Left", 0, 1, 30, 683.2, 127.6, 110, "Alien\nRaiders", {60, 150, 72}, kWhite),
      key("Lower Yellow", "S, Down, Pad1 A, Pad1 Down", 0, 2, 186.2, 683.2, 127.6, 110, "", {226, 190, 52}),
      key("Rattler", "D, Pad1 Right", 0, 4, 342.4, 683.2, 127.6, 110, "Rattler", {170, 70, 150}, kWhite),
  };
  made.chip = Model::Tms1100;
  made.program = {"m34078a", 2048, "9780c9c1ba89300b1bbe72c47e5fec68d8bb6a77"};
  made.output_array = {"tms1100_arcmania_output.pla", 365, "72eedd7fd41de9c9102219f325fe8668a7c02663"};
  made.off_line = 0x20;
  made.wire = wire_arcade_mania;
  return made;
}

// ---- Dark Tower ----

constexpr Print kDarkTowerPrints[] = {
    {P::Box, -6, 1, 51, 83, {16, 16, 18}},     {P::Box, -6, -3, 5, 6, {16, 16, 18}},
    {P::Box, 5.5, -3, 5, 6, {16, 16, 18}},     {P::Box, 17, -3, 5, 6, {16, 16, 18}},
    {P::Box, 28.5, -3, 5, 6, {16, 16, 18}},    {P::Box, 40, -3, 5, 6, {16, 16, 18}},
    {P::Box, 7.5, 4, 24.5, 19, {6, 6, 6}},     {P::Box, 1, 27, 37.5, 14.5, {38, 34, 30}},
    {P::Box, 1, 45, 37.5, 14.5, {38, 34, 30}}, {P::Box, 1, 63, 37.5, 14.5, {38, 34, 30}},
};
constexpr Lamp kDarkTowerLamps[] = {
    {0, 0, L::Digit, 9, 6, 10, 15},
    {1, 0, L::Digit, 20, 6, 10, 15},
    {2, 10, L::Card, 2.5, 32, 35, 7, "CURSED"},
    {3, 10, L::Card, 2.5, 32, 35, 7, "VICTORY"},
    {4, 10, L::Card, 2.5, 32, 35, 7, "WIZARD"},
    {5, 10, L::Card, 2.5, 32, 35, 7, "DRAGON"},
    {6, 10, L::Card, 2.5, 32, 35, 7, "GOLD KEY"},
    {7, 10, L::Card, 2.5, 32, 35, 7, "SCOUT"},
    {8, 10, L::Card, 2.5, 32, 35, 7, "WARRIOR"},
    {2, 9, L::Card, 2.5, 50, 35, 7, "LOST"},
    {3, 9, L::Card, 2.5, 50, 35, 7, "WARRIORS"},
    {4, 9, L::Card, 2.5, 50, 35, 7, "BAZAAR CLOSED"},
    {5, 9, L::Card, 2.5, 50, 35, 7, "SWORD"},
    {6, 9, L::Card, 2.5, 50, 35, 7, "SILVER KEY"},
    {7, 9, L::Card, 2.5, 50, 35, 7, "HEALER"},
    {8, 9, L::Card, 2.5, 50, 35, 7, "FOOD"},
    {2, 8, L::Card, 2.5, 68, 35, 7, "PLAGUE"},
    {3, 8, L::Card, 2.5, 68, 35, 7, "BRIGANDS"},
    {4, 8, L::Card, 2.5, 68, 35, 7, "KEY MISSING"},
    {5, 8, L::Card, 2.5, 68, 35, 7, "PEGASUS"},
    {6, 8, L::Card, 2.5, 68, 35, 7, "BRASS KEY"},
    {7, 8, L::Card, 2.5, 68, 35, 7, "GOLD"},
    {8, 8, L::Card, 2.5, 68, 35, 7, "BEAST"},
};
constexpr Scale kDarkTowerScale{6.2, 130, 30};

Game::Outputs wire_dark_tower(std::uint32_t r, std::uint32_t o) {
  if ((r & 0x10) != 0) { // the chip between is off: no lamps, digits or sound
    return {0, 0, r & 7, 0};
  }
  // R5 to R7 light the windows, one above the other, behind which the drum turns
  const std::uint32_t digit = (o & 0x80) != 0 ? 2 : 1;
  return {digit, bars(o, {5, 6, 1, 2, 3, 4, 0}) | ((r << 3) & 0x700), r & 7, binary_speaker(r & 0x400)};
}

TiGame make_dark_tower() {
  TiGame made;
  Game& game = made.game;
  game.id = "mbdtower";
  game.name = "Dark Tower";
  game.maker = "Milton Bradley";
  game.clock_hz = 425'000;
  game.cycles = kPeriods;
  game.grids = 9;
  game.share = 4;
  game.width = 500;
  game.height = 910;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{30, 30, 34}, {"DARK TOWER", {250, 572}, 20}, kDarkTowerScale, kDarkTowerPrints});
  };
  add_lamps(game.lights, kDarkTowerLamps, kDarkTowerScale, {255, 214, 140});
  game.buttons = {
      key("Yes/Buy", "Y, Return, Pad1 A", 2, 2, 116, 600, 84, 64, "Yes\nBuy", {60, 150, 72}, kWhite),
      key("Repeat", "R, Delete, Pad1 Back", 1, 2, 208, 600, 84, 64, "Repeat", {110, 170, 220}),
      key("No/End", "N, Pad1 B", 0, 2, 300, 600, 84, 64, "No\nEnd", {198, 44, 38}, kWhite),
      key("Haggle", "H, Pad1 X", 2, 4, 116, 672, 84, 64, "Haggle", {226, 190, 52}),
      key("Bazaar", "B, Pad1 LB", 1, 4, 208, 672, 84, 64, "Bazaar", {52, 98, 186}, kWhite),
      key("Clear Key", "C, Pad1 LStick", 0, 4, 300, 672, 84, 64, "Clear"),
      key("Tomb/Ruin", "T, Pad1 LT", 2, 8, 116, 744, 84, 64, "Tomb\nRuin", {52, 98, 186}, kWhite),
      key("Move Piece", "Space, Pad1 Start", 1, 8, 208, 744, 84, 64, "Move", {52, 98, 186}, kWhite),
      key("Sanctuary/Citadel", "S, Pad1 RT", 0, 8, 300, 744, 84, 64, "Sanctuary\nCitadel", {52, 98, 186}, kWhite),
      key("Dark Tower", "D, Pad1 Y", 2, 1, 116, 816, 84, 64, "Dark\nTower", {224, 118, 40}),
      key("Frontier", "F, Pad1 RB", 1, 1, 208, 816, 84, 64, "Frontier", {52, 98, 186}, kWhite),
      key("Inventory", "I, Pad1 RStick", 0, 1, 300, 816, 84, 64, "Inventory", {226, 190, 52}),
  };
  made.chip = Model::Tms1400;
  made.program = {"mp7332", 4096, "7edbff437da371390fa8f28b3d183f833eaa9be9"};
  made.output_array = {"tms1400_mbdtower_output.pla", 557, "72ce6d24cedf9c606f1742cd5620f75907246e87"};
  made.extra = Extra::Drum;
  made.wire = wire_dark_tower;
  return made;
}

} // namespace

std::vector<const TiGame*> board_games() {
  static const TiGame kChampionshipFootball = make_championship_football();
  static const TiGame kElectronicBattleCommand = make_electronic_battle_command();
  static const TiGame kLostTreasure = make_lost_treasure();
  static const TiGame kCodenameSector = make_codename_sector();
  static const TiGame kElectronicDetective = make_electronic_detective();
  static const TiGame kStopThief = make_stop_thief();
  static const TiGame kArcadeMania = make_arcade_mania();
  static const TiGame kDarkTower = make_dark_tower();
  return {&kChampionshipFootball, &kElectronicBattleCommand,
          &kLostTreasure,         &kCodenameSector,
          &kElectronicDetective,  &kStopThief,
          &kArcadeMania,          &kDarkTower};
}

} // namespace vitrine::cores::tms1000
