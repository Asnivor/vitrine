// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/tiger/k28o.cpp (the keys and their lines)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. A table for Vitrine's own machine; the
// picture of the case is ours.

#include "cores/k28o/case.h"

#include "cores/handhelds/shapes.h"

#include <array>
#include <cstddef>
#include <string_view>
#include <utility>

namespace vitrine::cores::k28o {
namespace {

using namespace handhelds;

constexpr std::size_t kColumns = 7;
constexpr std::size_t kHalves = 2;
constexpr std::size_t kDigits = 9;
constexpr double kKeyWidth = 58;
constexpr double kKeyHeight = 50;
constexpr double kLeft = 30;
constexpr double kPitch = 66;
constexpr double kTop = 322;
constexpr double kRowPitch = 64;

struct Key {
  const char* control;
  const char* host;
  const char* label;
};
// The wires say how the keys stand: the letters go through the seven columns downwards and then, on the other wires,
// upwards, so that a row has fourteen keys, the last four of them the calculator's.
constexpr std::array<std::array<Key, kColumns * kHalves>, 4> kKeys = {{
    {{{"Off", "Page Down", "OFF"},
      {"On", "Page Up", "ON"},
      {"Repeat", "Left, Pad1 X", "SAY\nAGAIN"},
      {"Prompt", "Right, Pad1 Y", "PROMPT"},
      {"Menu", "Home, Pad1 Back", "MENU"},
      {"Scroll", "End, Pad1 LB", "SCROLL"},
      {"Yes", "Up, Pad1 Up", "YES\nTRUE"},
      {"No", "Down, Pad1 Down", "NO\nFALSE"},
      {"Key <", ",, Pad1 Left", "<"},
      {"Key >", "., Pad1 Right", ">"},
      {"Key 7", "7, Keypad 7", "7"},
      {"Key 8", "8, Keypad 8", "8"},
      {"Key 9", "9, Keypad 9", "9"},
      {"Key /", "/, Keypad /", "/"}}},
    {{{"Key A", "A", "A"},
      {"Key B", "B", "B"},
      {"Key C", "C", "C"},
      {"Key D", "D", "D"},
      {"Key E", "E", "E"},
      {"Key F", "F", "F"},
      {"Key G", "G", "G"},
      {"Key H", "H", "H"},
      {"Key I", "I", "I"},
      {"Key J", "J", "J"},
      {"Key 4", "4, Keypad 4", "4"},
      {"Key 5", "5, Keypad 5", "5"},
      {"Key 6", "6, Keypad 6", "6"},
      {"Key *", "Keypad *", "X"}}},
    {{{"Key K", "K", "K"},
      {"Key L", "L", "L"},
      {"Key M", "M", "M"},
      {"Key N", "N", "N"},
      {"Key O", "O", "O"},
      {"Key P", "P", "P"},
      {"Key Q", "Q", "Q"},
      {"Key R", "R", "R"},
      {"Key S", "S", "S"},
      {"Key T", "T", "T"},
      {"Key 1", "1, Keypad 1", "1"},
      {"Key 2", "2, Keypad 2", "2"},
      {"Key 3", "3, Keypad 3", "3"},
      {"Key -", "-, Keypad -", "-"}}},
    {{{"Key U", "U", "U"},
      {"Key V", "V", "V"},
      {"Key W", "W", "W"},
      {"Key X", "X", "X"},
      {"Key Y", "Y", "Y"},
      {"Key Z", "Z", "Z"},
      {"Key '", "'", "'"},
      {"Select", "Space, Pad1 RB", "SELECT"},
      {"Clear", "Backspace, Delete, Pad1 B", "ERASE\nCLEAR"},
      {"Enter", "Return, Pad1 A, Pad1 Start", "ENTER\nSTART"},
      {"Key 0", "0, Keypad 0", "0"},
      {"Key .", "Keypad .", "."},
      {"Key =", "=, Keypad Enter", "="},
      {"Key +", "Keypad +", "+"}}},
}};

void draw_case(Drawing& surface) {
  surface.box(6, 4, 968, 604, 34, kBlack);
  surface.shaded_box(10, 8, 960, 596, 32, {58, 76, 132}, {36, 48, 96});
  surface.box(30, 28, 920, 172, 16, {20, 26, 54});
  surface.box(96, 48, 788, 108, 6, kBlack);
  surface.box(102, 54, 776, 96, 4, {10, 24, 26});
  surface.text("K-2-8", {150, 180}, 18, kWhite, 0.17);
  surface.text("TALKING LEARNING COMPUTER", {700, 180}, 14, kWhite);
  constexpr int kSlots = 24; // the loudspeaker
  for (int slot = 0; slot < kSlots; ++slot) {
    surface.box(318 + slot * 14.5, 224, 7, 62, 3, {16, 20, 40});
  }
}

// Seven wires go to each half of a row, the second half's in the other direction.
constexpr std::array<std::array<int, kHalves>, 4> kAnswers = {{{0, 4}, {1, 5}, {2, 6}, {3, 7}}};

[[nodiscard]] Game make_machine() {
  Game game;
  game.id = "k28o";
  game.name = "K-2-8 (1981)";
  game.maker = "Tiger Electronics";
  game.clock_hz = kClockHz;
  game.cycles = kCycleClocks;
  game.grids = kDigits;
  game.share = 11; // the places are shown in turns, and a little less than their share is all
  game.width = 980;
  game.height = 612;
  game.behind = {58, 60, 64};
  game.draw = draw_case;
  constexpr Colour kGlow{60, 255, 214};
  for (std::size_t digit = 0; digit < kDigits; ++digit) {
    constexpr double kFirst = 154;
    constexpr double kApart = 84;
    const double x = kFirst + static_cast<double>(digit) * kApart;
    const int grid = static_cast<int>(digit);
    add_letter(game.lights, {grid, 0, {x, 102}, 66, kGlow, false});
    game.lights.push_back(disc(grid, 14, x - 38, 122, 7, kGlow)); // a point, and the tail that makes it a comma
    game.lights.push_back(bar(grid, 15, x - 37, 132, 5, 9, kGlow));
  }
  for (std::size_t row = 0; row < kKeys.size(); ++row) {
    for (std::size_t place = 0; place < kKeys[row].size(); ++place) {
      const Key& it = kKeys[row][place];
      const std::size_t half = place / kColumns;
      const std::size_t column = half == 0 ? kColumns - 1 - place : place - kColumns;
      const std::string_view name = it.label;
      const bool sign = name.size() == 1;
      const bool figures = place >= 10;
      const Colour cap = figures ? Colour{240, 196, 72} : sign ? kWhite : Colour{226, 112, 62};
      Button button = key(it.control, it.host, static_cast<int>(column), 1 << kAnswers[row][half],
                          kLeft + static_cast<double>(place) * kPitch, kTop + static_cast<double>(row) * kRowPitch,
                          kKeyWidth, kKeyHeight, it.label, cap);
      if (std::string_view(it.control) == "On") {
        button.power = Button::Power::On;
      }
      game.buttons.push_back(std::move(button));
    }
  }
  return game;
}

} // namespace

const Game& machine() {
  static const Game kMachine = make_machine();
  return kMachine;
}

} // namespace vitrine::cores::k28o
