// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/tiger/k28.cpp (the keys and their lines)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. A table for Vitrine's own machine; the
// picture of the case is ours.

#include "cores/k28/case.h"

#include "cores/handhelds/shapes.h"

#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

namespace vitrine::cores::k28 {
namespace {

using namespace handhelds;

constexpr int kColumns = 9;
constexpr std::size_t kDigits = 8;
constexpr double kKeyWidth = 74;
constexpr double kKeyHeight = 58;
constexpr double kLeft = 32;
constexpr double kPitch = 82;
constexpr double kTop = 300;
constexpr double kRowPitch = 72;

struct Key {
  const char* control;
  const char* host;
  const char* label;
};
// The rows of the matrix are those of the keyboard.
constexpr std::array<std::array<Key, kColumns>, 4> kKeys = {{
    {{{"Off", "Page Down", "OFF"},
      {"On", "Page Up", "ON"},
      {"Repeat", "Left, Pad1 X", "REPEAT"},
      {"Prompt", "Right, Pad1 Y", "PROMPT"},
      {"Menu", "Home, Pad1 Back", "MENU"},
      {"Module", "End, Pad1 LB", "MODULE"},
      {"Select", "Space, Pad1 RB", "SELECT"},
      {"Clear", "Delete, Pad1 B", "CLEAR"},
      {"Key '", "'", "'"}}},
    {{{"Key A", "A, 1, Keypad 1, Pad1 Left", "A\n1"},
      {"Key B", "B, 2, Keypad 2, Pad1 Up", "B\n2"},
      {"Key C", "C, 3, Keypad 3, Pad1 Right", "C\n3"},
      {"Key D", "D, 4, Keypad 4, Pad1 Down", "D\n4"},
      {"Key E", "E, 5, Keypad 5", "E\n5"},
      {"Key F", "F, 6, Keypad 6", "F\n6"},
      {"Key G", "G, 7, Keypad 7", "G\n7"},
      {"Key H", "H, 8, Keypad 8", "H\n8"},
      {"Key I", "I, 9, Keypad 9", "I\n9"}}},
    {{{"Key J", "J, 0, Keypad 0", "J\n0"},
      {"Key K", "K, Keypad +", "K\n+"},
      {"Key L", "L, -, Keypad -", "L\n-"},
      {"Key M", "M, Keypad *", "M\nX"},
      {"Key N", "N, /, Keypad /", "N\n/"},
      {"Key O", "O", "O"},
      {"Key P", "P", "P"},
      {"Key Q", "Q", "Q"},
      {"Key R", "R", "R"}}},
    {{{"Key S", "S", "S"},
      {"Key T", "T", "T"},
      {"Key U", "U", "U"},
      {"Key V", "V", "V"},
      {"Key W", "W", "W"},
      {"Key X", "X", "X"},
      {"Key Y", "Y", "Y"},
      {"Key Z", "Z", "Z"},
      {"Enter", "Return, Keypad Enter, Pad1 A, Pad1 Start", "ENTER"}}},
}};

void draw_case(Drawing& surface) {
  surface.box(6, 4, 788, 604, 34, kBlack);
  surface.shaded_box(10, 8, 780, 596, 32, {226, 224, 216}, {196, 194, 186});
  surface.box(30, 30, 740, 176, 16, {40, 60, 120});
  surface.box(76, 54, 648, 108, 6, kBlack);
  surface.box(82, 60, 636, 96, 4, {150, 158, 150});
  surface.text("K-2-8", {150, 186}, 18, kWhite, 0.17);
  surface.text("TALKING LEARNING COMPUTER", {530, 186}, 14, kWhite);
  constexpr int kSlots = 24; // the loudspeaker
  for (int slot = 0; slot < kSlots; ++slot) {
    surface.box(228 + slot * 14.5, 224, 7, 50, 3, {92, 92, 90});
  }
}

[[nodiscard]] Game make_machine() {
  Game game;
  game.id = "k28";
  game.name = "K-2-8";
  game.maker = "Tiger Electronics";
  game.clock_hz = kMainClockHz;
  game.cycles = 6;
  game.grids = kDigits;
  game.share = 9; // the places are shown in turns, and a little less than their share is all
  game.width = 800;
  game.height = 612;
  game.behind = {58, 60, 64};
  game.draw = draw_case;
  constexpr Colour kInk{34, 38, 40};
  for (std::size_t digit = 0; digit < kDigits; ++digit) {
    constexpr double kFirst = 127;
    constexpr double kApart = 78;
    add_letter(game.lights,
               {static_cast<int>(digit), 0, {kFirst + static_cast<double>(digit) * kApart, 108}, 66, kInk, false});
  }
  for (Light& light : game.lights) {
    light.ink = true;
    light.unlit = 0;
  }
  for (std::size_t row = 0; row < kKeys.size(); ++row) {
    for (std::size_t column = 0; column < kKeys[row].size(); ++column) {
      const Key& it = kKeys[row][column];
      const bool letter = row != 0 && std::string_view(it.control) != "Enter";
      Button button = key(it.control, it.host, static_cast<int>(column), 1 << row,
                          kLeft + static_cast<double>(column) * kPitch, kTop + static_cast<double>(row) * kRowPitch,
                          kKeyWidth, kKeyHeight, it.label, letter ? kWhite : Colour{226, 142, 52});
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

} // namespace vitrine::cores::k28
