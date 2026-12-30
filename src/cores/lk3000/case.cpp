// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/lk3000.cpp (the keys, what stands on them and their lines)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. A table for Vitrine's own machine; the
// picture of the case is ours, after photographs of Nixdorf's.

#include "cores/lk3000/case.h"

#include "cores/handhelds/shapes.h"

#include <array>
#include <cstddef>
#include <utility>

namespace vitrine::cores::lk3000 {
namespace {

using namespace handhelds;

constexpr double kKeyWidth = 50;
constexpr double kKeyHeight = 36;
constexpr double kLeft = 44;
constexpr double kPitch = 68;
constexpr double kTop = 246;
constexpr double kRowPitch = 84;
constexpr double kApartRight = 72; // before the six keys on the right
constexpr std::size_t kColumns = 9;
constexpr std::size_t kInRows = 3 * kColumns;

struct Key {
  const char* control;
  const char* host;
  const char* label;
  const char* above; // on the plate over it
  int line;
  int bit;
};
// Three rows of nine, then the six on the right in pairs.
constexpr std::array<Key, 33> kKeys = {{
    {"Key A", "A", "A", "MET", 0, 0},
    {"Key B", "B", "B", "US", 0, 1},
    {"Key C", "C", "C", "X>M", 0, 2},
    {"Key D", "D", "D", "K", 0, 3},
    {"Key E", "E, 7, Keypad 7", "E", "7", 3, 0},
    {"Key F", "F, 8, Keypad 8", "F", "8", 3, 1},
    {"Key G", "G, 9, Keypad 9", "G", "9", 3, 2},
    {"Key H", "H, Keypad /", "H", "/", 3, 3},
    {"Key I", "I, Keypad *", "I", "X", 6, 3},
    {"Key J", "J", "J", "C1", 1, 0},
    {"Key K", "K", "K", "C2", 1, 1},
    {"Key L", "L", "L", "RM", 1, 2},
    {"Key M", "M", "M", "%", 1, 3},
    {"Key N", "N, 4, Keypad 4", "N", "4", 4, 0},
    {"Key O", "O, 5, Keypad 5", "O", "5", 4, 1},
    {"Key P", "P, 6, Keypad 6", "P", "6", 4, 2},
    {"Key Q", "Q, Keypad +", "Q", "+", 4, 3},
    {"Key R", "R, -, Keypad -", "R", "-", 6, 2},
    {"Key S", "S", "S", "EXC", 2, 0},
    {"Key T", "T", "T", "+/-", 2, 1},
    {"Key U", "U", "U", "M+", 2, 2},
    {"Key V", "V, 0, Keypad 0", "V", "0", 2, 3},
    {"Key W", "W, 1, Keypad 1", "W", "1", 5, 0},
    {"Key X", "X, 2, Keypad 2", "X", "2", 5, 1},
    {"Key Y", "Y, 3, Keypad 3", "Y", "3", 5, 2},
    {"Key Z", "Z, ., Keypad .", "Z", ".", 5, 3},
    {"Space", "Space, =, Keypad Enter, Pad1 A", "sp", "=", 7, 2},
    {"F", "F1, Pad1 Y", "f", "", 7, 3},
    {"Clear", "Delete, Pad1 B", "clr", "", 0, -1}, // to the processor's reset line
    {"Backspace", "Left, Pad1 Left", "bs", "P1", 6, 1},
    {"Question", "/, Pad1 X", "?", "P2", 6, 0},
    {"Step", "Tab, Right, Pad1 Right", "stp", "P3", 7, 1},
    {"Define", "Return, Pad1 Start", "def", "P4", 7, 0},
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

[[nodiscard]] Point place_of(std::size_t index) {
  if (index < kInRows)
    return {kLeft + static_cast<double>(index % kColumns) * kPitch,
            kTop + static_cast<double>(index / kColumns) * kRowPitch};
  const std::size_t rest = index - kInRows;
  return {kLeft + static_cast<double>(kColumns + rest % 2) * kPitch + kApartRight,
          kTop + static_cast<double>(rest / 2) * kRowPitch};
}

void draw_case(Drawing& surface) {
  constexpr Colour kPlate{188, 186, 180};
  surface.box(6, 4, 870, 502, 22, kBlack);
  surface.shaded_box(10, 8, 862, 494, 20, {58, 58, 60}, {34, 34, 36});
  surface.box(30, 28, 250, 146, 10, {150, 148, 142});
  surface.box(32, 30, 246, 142, 9, kPlate);
  surface.text("LEXICON", {155, 74}, 26, {30, 30, 32}, 0.16);
  surface.text("LK-3000", {112, 134}, 20, {30, 30, 32});
  surface.box(204, 122, 50, 22, 3, {18, 18, 20}); // the power switch
  surface.box(228, 124, 22, 18, 2, {70, 70, 72});
  surface.box(296, 28, 556, 146, 10, kBlack);
  surface.box(302, 34, 544, 134, 8, {34, 8, 10});
  surface.box(24, 200, 834, 280, 10, {150, 148, 142});
  surface.box(26, 202, 830, 276, 9, kPlate);
  for (std::size_t index = 0; index < kKeys.size(); ++index) {
    const Point at = place_of(index);
    if (*kKeys[index].above != '\0')
      surface.text(kKeys[index].above, {at.x + kKeyWidth / 2, at.y - 13}, 14, {30, 30, 32});
  }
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
  game.width = 882;
  game.height = 510;
  game.behind = {58, 60, 64};
  game.draw = draw_case;
  for (std::size_t place = 0; place < kPlaces; ++place) { // the first is the rightmost
    constexpr double kLast = 828;
    constexpr double kApart = 33.6;
    add_place(game.lights, static_cast<int>(place), kLast - static_cast<double>(place) * kApart, 101);
  }
  for (std::size_t index = 0; index < kKeys.size(); ++index) {
    const Key& it = kKeys[index];
    const Point at = place_of(index);
    const bool letter = index < 26;
    Button button =
        key(it.control, it.host, it.line, it.bit < 0 ? 0 : 1 << it.bit, at.x, at.y, kKeyWidth, kKeyHeight, it.label,
            letter ? Colour{40, 40, 44} : Colour{150, 112, 58}, letter ? Colour{240, 190, 60} : Colour{28, 24, 20});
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
