// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/entex/sag.cpp (the buttons, the switches and their lines) and
// src/mame/layout/sag.lay (CC0-1.0, where the lights are) Modifications: Copyright (C) 2026 Vitrine contributors,
// GPL-3.0-or-later. A table for Vitrine's own machine; the picture of the case is ours.

#include "cores/selectagame/case.h"

#include "cores/handhelds/shapes.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>
#include <vector>

namespace vitrine::cores::selectagame {
namespace {

using namespace handhelds;

constexpr int kWidth = 640;
constexpr int kHeight = 1080;

// The display is measured in units of its own; the visitors sit at the bottom.
constexpr double kUnit = 22;
constexpr double kLeft = 70;
constexpr double kTop = 230;
constexpr double kFieldLeft = 9;
constexpr double kDisplayWidth = 22.7;
constexpr double kDisplayHeight = 23;

constexpr Colour kCyan{102, 255, 242};
constexpr Colour kOrange{255, 102, 38};

[[nodiscard]] Light lamp(int grid, int segment, double x, double y, const Colour& colour) {
  Light light = bar(grid, segment, kLeft + x * kUnit, kTop + y * kUnit, 1.7 * kUnit, 0.9 * kUnit, colour);
  light.corner = 0.45 * kUnit;
  light.unlit = 0.09;
  return light;
}

void add_field(std::vector<Light>& lights) {
  constexpr int kRows = 8;
  constexpr int kColumns = 7;
  for (int row = 0; row < kRows; ++row) {
    for (int column = 0; column < kColumns; ++column) {
      const double x = kFieldLeft + 2.0 * (kColumns - 1 - column);
      const double y = 3.0 * (kRows - 1 - row);
      lights.push_back(lamp(row, column * 2, x, y - 0.05, kCyan));
      lights.push_back(lamp(row, column * 2 + 1, x, y + 1.1, kOrange));
    }
  }
}

// The digits lie on their side, to be read from between the players.
void add_score_digit(std::vector<Light>& lights, int grid, double y) {
  constexpr int kLastPlate = 10; // the plates 10 to 4 are the bars a to g
  const Point centre{kLeft + 1.45 * kUnit, kTop + y * kUnit};
  std::vector<Light> digit;
  add_digit(digit, {grid, 0, centre, 2.1 * kUnit, kCyan, false});
  const auto turned = [&](const Point& from) {
    return Point{centre.x + from.y - centre.y, centre.y - from.x + centre.x};
  };
  for (Light& light : digit) {
    light.at = turned(light.at);
    light.to = turned(light.to);
    light.segment = kLastPlate - light.segment;
    light.unlit = 0.09;
    lights.push_back(light);
  }
}

// Seven buttons for each side: four like a cross and three in a row.
struct Place {
  double x; // from the left of the player who has them, and from their end of the field
  double y;
};
constexpr double kKey = 58;
constexpr double kBlock = 124 + kKey;
constexpr std::array<Place, 7> kPlaces = {{{134, 0}, {200, 62}, {134, 124}, {68, 62}, {344, 62}, {418, 62}, {492, 62}}};

struct Contact {
  const char* host;
  int line;
  int bits;
};
constexpr std::array<Contact, 7> kVisitors = {{{"Up, Pad1 Up", 3, 2},
                                               {"Right, Pad1 Right", 2, 2},
                                               {"Down, Pad1 Down", 5, 2},
                                               {"Left, Pad1 Left", 4, 2},
                                               {"X, Pad1 X", 1, 2},
                                               {"C, Pad1 B", 0, 2},
                                               {"Z, Space, Pad1 A", 0, 4}}};
constexpr std::array<Contact, 7> kHome = {{{"I, Pad2 Up", 5, 1},
                                           {"L, Pad2 Right", 4, 1},
                                           {"K, Pad2 Down", 3, 1},
                                           {"J, Pad2 Left", 2, 1},
                                           {"N, Pad2 X", 1, 1},
                                           {"M, Pad2 B", 0, 1},
                                           {"B, Pad2 A", 1, 4}}};

// As somebody at the other end sees it, save that the lettering stands upright for them as well.
[[nodiscard]] Point across(const Point& at) { return {kWidth - at.x, kHeight - at.y}; }

void draw_case(Drawing& surface, bool from_home) {
  const auto place = [&](const Point& at) { return from_home ? across(at) : at; };
  const double display = from_home ? kHeight - kTop - kDisplayHeight * kUnit : kTop;
  const double left = from_home ? kWidth - kLeft - kDisplayWidth * kUnit : kLeft;
  surface.box(6, 4, kWidth - 12, kHeight - 8, 40, kBlack);
  surface.shaded_box(10, 8, kWidth - 20, kHeight - 16, 38, {60, 60, 64}, {38, 38, 42});
  surface.box(left - 22, display - 18, kDisplayWidth * kUnit + 44, kDisplayHeight * kUnit + 36, 10, {168, 168, 164});
  surface.box(left - 14, display - 10, kDisplayWidth * kUnit + 28, kDisplayHeight * kUnit + 20, 6, {10, 16, 18});
  surface.line(place({kLeft + 5.8 * kUnit, kTop}), place({kLeft + 5.8 * kUnit, kTop + kDisplayHeight * kUnit}), 2, {52, 60, 62});
  surface.text("HOME", place({170, 40}), 13, kWhite);
  surface.text("VISITORS", place({470, 1040}), 13, kWhite);
  surface.text("ENTEX SELECT-A-GAME", place({kWidth / 2.0, 778}), 15, kWhite, 0.15);
}

[[nodiscard]] Game make_machine(bool from_home) {
  Game game;
  game.id = "selectagame";
  game.name = "Select-A-Game";
  game.maker = "Entex";
  game.clock_hz = kClockHz;
  game.cycles = 1; // the cartridge's processor says
  game.grids = kGrids;
  game.share = 16;
  game.width = kWidth;
  game.height = kHeight;
  game.behind = {96, 92, 86};
  game.draw = [from_home](Drawing& surface) { draw_case(surface, from_home); };
  add_field(game.lights);
  constexpr std::array<int, 9> kGridOf = {-1, 8, 9, -1, 10, 11, -1, 12, 13}; // three places have no wires
  for (std::size_t digit = 0; digit < kGridOf.size(); ++digit) {
    if (kGridOf[digit] >= 0) {
      add_score_digit(game.lights, kGridOf[digit], kDisplayHeight - 2.75 - 2.0 * static_cast<double>(digit));
    }
  }

  constexpr double kVisitorsTop = 864;
  constexpr double kHomeTop = 22;
  constexpr Colour kCap{214, 74, 40};
  for (std::size_t index = 0; index < kPlaces.size(); ++index) {
    const std::string number = std::to_string(index + 1);
    const Contact& contact = kVisitors[index];
    game.buttons.push_back(round_key("P1 Button " + number, contact.host, contact.line, contact.bits, kPlaces[index].x,
                                     kVisitorsTop + kPlaces[index].y, kKey, number, kCap));
  }
  for (std::size_t index = 0; index < kPlaces.size(); ++index) {
    const std::string number = std::to_string(index + 1);
    const Contact& contact = kHome[index];
    game.buttons.push_back(round_key("P2 Button " + number, contact.host, contact.line, contact.bits,
                                     kWidth - kPlaces[index].x - kKey, kHomeTop + kBlock - kPlaces[index].y - kKey,
                                     kKey, number, kCap));
  }
  game.switches = {
      slide("Players Switch", "3, Pad1 Back", "Players", {{"Demo", 2, 4}, {"1", 4, 4}, {"2", 0, 0}}, 80, 824, 96, 16),
      slide("Skill Switch", "2, Pad1 LT", "Skill level", {{"1", 0, 0}, {"2", 3, 4}}, 290, 824, 60, 16),
      slide("Game Switch", "1, Pad1 RT", "Game", {{"1", 5, 4}, {"2", 0, 0}}, 470, 824, 60, 16),
  };
  game.switches.front().first = 1;
  if (from_home) {
    for (Light& light : game.lights) {
      light.at = across(light.at);
      light.to = across(light.to);
    }
    const auto turn = [](auto& item) {
      item.x = kWidth - item.x - item.width;
      item.y = kHeight - item.y - item.height;
    };
    std::ranges::for_each(game.buttons, turn);
    std::ranges::for_each(game.switches, turn);
  }
  return game;
}

} // namespace

const Game& machine() {
  static const Game kMachine = make_machine(false);
  return kMachine;
}
const Game& machine_from_home() {
  static const Game kMachine = make_machine(true);
  return kMachine;
}

} // namespace vitrine::cores::selectagame
