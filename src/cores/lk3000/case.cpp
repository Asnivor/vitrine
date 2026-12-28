// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/misc/lk3000.cpp (the keys, what stands on them and their lines)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. A table for Vitrine's own machine; the
// picture of the case is ours.

#include "cores/lk3000/case.h"

#include "cores/handhelds/shapes.h"

#include <array>
#include <cstddef>
#include <utility>

namespace vitrine::cores::lk3000 {
namespace {

using namespace handhelds;

constexpr double kKeyWidth = 58;
constexpr double kKeyHeight = 44;
constexpr double kLeft = 30;
constexpr double kPitch = 68;
constexpr double kTop = 226;
constexpr double kRowPitch = 60;
constexpr std::size_t kColumns = 9;

struct Key {
  const char* control;
  const char* host;
  const char* label;
  int line;
  int bit;
};
// The letters in their order; the calculator's signs on them then stand as on a calculator.
constexpr std::array<Key, 33> kKeys = {{
    {"Key A", "A", "A\nMET", 0, 0},
    {"Key B", "B", "B\nUS", 0, 1},
    {"Key C", "C", "C\nX>M", 0, 2},
    {"Key D", "D", "D\nK", 0, 3},
    {"Key E", "E, 7, Keypad 7", "E\n7", 3, 0},
    {"Key F", "F, 8, Keypad 8", "F\n8", 3, 1},
    {"Key G", "G, 9, Keypad 9", "G\n9", 3, 2},
    {"Key H", "H, Keypad /", "H\n/", 3, 3},
    {"Key I", "I, Keypad *", "I\nX", 6, 3},
    {"Key J", "J", "J\nC1", 1, 0},
    {"Key K", "K", "K\nC2", 1, 1},
    {"Key L", "L", "L\nRM", 1, 2},
    {"Key M", "M", "M\n%", 1, 3},
    {"Key N", "N, 4, Keypad 4", "N\n4", 4, 0},
    {"Key O", "O, 5, Keypad 5", "O\n5", 4, 1},
    {"Key P", "P, 6, Keypad 6", "P\n6", 4, 2},
    {"Key Q", "Q, Keypad +", "Q\n+", 4, 3},
    {"Key R", "R, -, Keypad -", "R\n-", 6, 2},
    {"Key S", "S", "S\nEXC", 2, 0},
    {"Key T", "T", "T\n+/-", 2, 1},
    {"Key U", "U", "U\nM+", 2, 2},
    {"Key V", "V, 0, Keypad 0", "V\n0", 2, 3},
    {"Key W", "W, 1, Keypad 1", "W\n1", 5, 0},
    {"Key X", "X, 2, Keypad 2", "X\n2", 5, 1},
    {"Key Y", "Y, 3, Keypad 3", "Y\n3", 5, 2},
    {"Key Z", "Z, ., Keypad .", "Z\n.", 5, 3},
    {"Space", "Space, =, Keypad Enter, Pad1 A", "SP\n=", 7, 2},
    {"F", "F1, Pad1 Y", "F", 7, 3},
    {"Clear", "Delete, Pad1 B", "CLR", 0, -1}, // to the processor's reset line
    {"Question", "/, Pad1 X", "?\nP2", 6, 0},
    {"Backspace", "Left, Pad1 Left", "BS\nP1", 6, 1},
    {"Step", "Tab, Right, Pad1 Right", "STP\nP3", 7, 1},
    {"Define", "Return, Pad1 Start", "DEF\nP4", 7, 0},
}};

// The sixteen bars of a place, in the DL1414's order: the halves of the top, down the right side, the halves of the
// bottom, up the left side, the halves of the middle, the upright's, and the slanting ones from the lower left on.
void add_place(std::vector<Light>& lights, int grid, double x, double y) {
  constexpr double kTall = 15;
  constexpr double kWide = 9.5;
  constexpr double kGap = 1.6;
  constexpr double kSlant = 2.2;
  struct Bar {
    double x1, y1, x2, y2;
  };
  constexpr std::array<Bar, 16> kBars = {{{-kWide + kGap, -kTall, -kGap / 2, -kTall},
                                          {kGap / 2, -kTall, kWide - kGap, -kTall},
                                          {kWide, -kTall + kGap, kWide, -kGap},
                                          {kWide, kGap, kWide, kTall - kGap},
                                          {kGap / 2, kTall, kWide - kGap, kTall},
                                          {-kWide + kGap, kTall, -kGap / 2, kTall},
                                          {-kWide, kGap, -kWide, kTall - kGap},
                                          {-kWide, -kTall + kGap, -kWide, -kGap},
                                          {-kWide + kGap, 0, -kGap, 0},
                                          {kGap, 0, kWide - kGap, 0},
                                          {0, -kTall + kGap * 1.5, 0, -kGap},
                                          {0, kGap, 0, kTall - kGap * 1.5},
                                          {-kGap, kGap * 1.5, -kWide + kGap * 1.5, kTall - kGap * 1.8},
                                          {-kWide + kGap * 1.5, -kTall + kGap * 1.8, -kGap, -kGap * 1.5},
                                          {kGap, -kGap * 1.5, kWide - kGap * 1.5, -kTall + kGap * 1.8},
                                          {kGap, kGap * 1.5, kWide - kGap * 1.5, kTall - kGap * 1.8}}};
  const auto point = [&](double dx, double dy) { return Point{x + dx - dy / kTall * kSlant, y + dy}; };
  for (std::size_t index = 0; index < kBars.size(); ++index) {
    const Bar& it = kBars[index];
    Light light;
    light.grid = grid;
    light.segment = static_cast<int>(index);
    light.shape = Light::Shape::Stroke;
    light.at = point(it.x1, it.y1);
    light.to = point(it.x2, it.y2);
    light.width = 1.9;
    light.unlit = 0.07;
    lights.push_back(light);
  }
}

void draw_case(Drawing& surface) {
  surface.box(6, 4, 658, 484, 26, kBlack);
  surface.shaded_box(10, 8, 650, 476, 24, {74, 60, 52}, {48, 40, 36});
  surface.box(28, 28, 614, 150, 10, {168, 160, 146});
  surface.box(48, 48, 574, 80, 6, kBlack);
  surface.box(54, 54, 562, 68, 4, {38, 8, 10});
  surface.text("LEXICON", {112, 154}, 17, kBlack, 0.16);
  surface.text("LK-3000", {560, 154}, 14, kBlack);
  surface.box(24, 200, 622, 268, 10, {30, 28, 28});
}

[[nodiscard]] Game make_machine() {
  Game game;
  game.id = "lk3000";
  game.name = "LK-3000";
  game.maker = "Lexicon";
  game.clock_hz = kClockHz;
  game.cycles = 4;
  game.grids = kPlaces;
  game.share = static_cast<int>(kPlaces) + 1; // the places are shown in turns, and a little less than its share is all
  game.width = 670;
  game.height = 492;
  game.behind = {58, 60, 64};
  game.draw = draw_case;
  for (std::size_t place = 0; place < kPlaces; ++place) { // the first is the rightmost
    constexpr double kLast = 591;
    constexpr double kApart = 34.1;
    add_place(game.lights, static_cast<int>(place), kLast - static_cast<double>(place) * kApart, 88);
  }
  for (std::size_t index = 0; index < kKeys.size(); ++index) {
    const Key& it = kKeys[index];
    const bool letter = index < 26;
    // The last six stand under the middle.
    const double column = static_cast<double>(index % kColumns) + (index >= 3 * kColumns ? 1.5 : 0);
    const std::size_t row = index / kColumns;
    Button button = key(it.control, it.host, it.line, it.bit < 0 ? 0 : 1 << it.bit, kLeft + column * kPitch,
                        kTop + static_cast<double>(row) * kRowPitch - 8, kKeyWidth, kKeyHeight, it.label,
                        letter ? Colour{232, 226, 210} : Colour{206, 126, 60});
    if (it.bit < 0) {
      button.power = Button::Power::Restart;
    }
    game.buttons.push_back(std::move(button));
  }
  return game;
}

} // namespace

const Game& machine() {
  static const Game kMachine = make_machine();
  return kMachine;
}

} // namespace vitrine::cores::lk3000
