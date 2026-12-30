// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (c) hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/rzone.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/lcdgames/games.h"

#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::lcdgames {
namespace {

using Chip = devices::Sm510Model;

constexpr std::string_view kTiger = "Tiger Electronics";

// The console's buttons, as they come out of its shift register.
std::vector<Key> console_keys() {
  return {{"Power On"},
          {"P1 Up"},
          {"P1 Right"},
          {"P1 Left"},
          {"P1 Down"},
          {.control = "P1 Button 1", .label = "A"},
          {.control = "P1 Button 2", .label = "B"},
          {.control = "P1 Button 3", .label = "C"},
          {.control = "P1 Button 4", .label = "D"},
          {"Sound"},
          {"Select"},
          {"Power Off"},
          {"Pause"},
          {"Start"}};
}

std::vector<Game> make_games() {
  std::vector<Game> games;
  games.push_back({.id = "rzbatfor",
                   .name = "R-Zone: Batman Forever",
                   .year = 1995,
                   .chip = Chip::Sm512,
                   .program = {"12_02.program", "b356ff80b628244da588b4748404b78d7a57eccd", 4096, {}},
                   .melody = {"12_02.melody", "f0706c5100c090c65fcb2d768b5a5b4a55b29e04", 256, {}},
                   .panes = {{{"rzbatfor.svg", "31a2a1e9209c0f77dbc268cddbfa4a67478734a7", 652556, {}}, 1368, 1080}},
                   .keys = console_keys(),
                   .maker = kTiger,
                   .socket = Socket::TwoSounds});
  games.push_back({.id = "rztoshden",
                   .name = "R-Zone: Battle Arena Toshinden",
                   .year = 1996,
                   .chip = Chip::Sm510,
                   .program = {"ml4", "f94e4a17ffe90adcc6046070034be9b777f72288", 4096, {}},
                   .panes = {{{"rztoshden.svg", "4f040d3c7dc06d66b4f06942e610a64c11e5cd4d", 857474, {}}, 1392, 1080}},
                   .keys = console_keys(),
                   .maker = kTiger,
                   .direct_sound = true,
                   .socket = Socket::Simple});
  games.push_back({.id = "rzindy500",
                   .name = "R-Zone: Indy 500",
                   .year = 1996,
                   .chip = Chip::Sm510,
                   .program = {"10_22", "64264499d45a566fa9a0801c20e7fa27eac18da6", 4096, {}},
                   .panes = {{{"rzindy500.svg", "014b9123d81fba1488b4a22a6b6fd0c09e22c1ea", 533411, {}}, 1425, 1080}},
                   .keys = console_keys(),
                   .maker = kTiger,
                   .direct_sound = true,
                   .socket = Socket::Simple});
  return games;
}

} // namespace

std::span<const Game> rzone_games() {
  static const std::vector<Game> kGames = make_games();
  return kGames;
}

} // namespace vitrine::cores::lcdgames
