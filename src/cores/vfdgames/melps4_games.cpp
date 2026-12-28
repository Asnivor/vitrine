// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/hh_melps4.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. How the games are wired as tables of pins.

#include "cores/vfdgames/games.h"

namespace vitrine::cores::vfdgames {

std::span<const Game> melps4_games() {
  static const std::vector<Game> kGames = {
      {.id = "cfrogger",
       .name = "Frogger",
       .maker = "Coleco",
       .year = 1982,
       .chip = Chip::M58846,
       .clock_hz = 600'000,
       .cycles = 6,
       .program = {"m58846-701p", "7fa53b617f4bb54be32eb209e9b88131e11cb518", 4096},
       .drawing = {"cfrogger.svg", "d1b3f504a649c29b2f47ee1715d47dfd0f3eca05", 786254},
       .width = 500,
       .height = 1080,
       .grids = "D0-D11",
       .plates = "S0-G3",
       .strobes = "F0-F1",
       .speaker = "T0",
       .keys = {{"P1 Up", 0, "K0"},
                {"P1 Right", 0, "K1"},
                {"P1 Left", 1, "K0"},
                {"P1 Down", 1, "K1"},
                {"Start", kDirect, "RESET"}},
       .switches = {{"Skill Switch", "Skill level", {{"1"}, {"2", kDirect, "K3"}}}}},
      {.id = "gjungler",
       .name = "Jungler",
       .maker = "Gakken",
       .year = 1982,
       .chip = Chip::M58846,
       .clock_hz = 600'000,
       .cycles = 6,
       .program = {"m58846-702p", "3389bc115d1df8d01a30611fa9e95a900d32b29b", 4096},
       .drawing = {"gjungler.svg", "e25002377a6eab25607949b6cc49894fbdaa44a9", 419707},
       .width = 481,
       .height = 1080,
       .grids = "D0-D11",
       .plates = "S0-U0",
       .strobes = "G0-G1",
       .speaker = "T0",
       .keys = {{"P1 Left", 0, "K0"},
                {"P1 Right", 0, "K1"},
                {"P1 Down", 1, "K0"},
                {"P1 Up", 1, "K1"},
                {"P1 Button", kDirect, "K2"},
                {"Start", kDirect, "RESET"}},
       .switches = {{"Skill Switch", "Game", {{"A", kDirect, "K3"}, {"B"}}}}},
  };
  return kGames;
}

} // namespace vitrine::cores::vfdgames
