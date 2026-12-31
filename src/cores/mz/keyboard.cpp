// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Juergen Buchmueller, Dirk Best
// Derived from: MAME @ db241df3f0 src/mame/sharp/mz700.cpp and mz700_m.cpp
// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Miodrag Milanovic
// Derived from: MAME @ db241df3f0 src/mame/sharp/mz80.cpp, mz80_m.cpp and mz80_v.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/mz/keyboard.h"

#include <algorithm>
#include <iterator>
#include <sstream>

namespace vitrine::cores::mz {
namespace {

// Each line follows the 74145 output, least significant bit first.
// Unused positions stay high even when the other contacts close.
constexpr const char* kColour[] = {
    "CR",    ":", ";",    "",      "ALPHA", "£",  "GRAPH", "_",     // Row 0
    "",      "",  "",     "]",     "[",     "@",  "Z",     "Y",     // Row 1
    "X",     "W", "V",    "U",     "T",     "S",  "R",     "Q",     // Row 2
    "P",     "O", "N",    "M",     "L",     "K",  "J",     "I",     // Row 3
    "H",     "G", "F",    "E",     "D",     "C",  "B",     "A",     // Row 4
    "8",     "7", "6",    "5",     "4",     "3",  "2",     "1",     // Row 5
    ".",     ",", "9",    "0",     "SPACE", "-",  "^",     "\\",    // Row 6
    "/",     "?", "Left", "Right", "Down",  "Up", "DEL",   "INST",  // Row 7
    "SHIFT", "",  "",     "",      "",      "",   "CTRL",  "BREAK", // Row 8
    "",      "",  "",     "F5",    "F4",    "F3", "F2",    "F1",    // Row 9
};

constexpr const char* kGrid[] = {
    "1",     "3",     "5",    "7",     "9",  "-",      "G2",  "G4",  // Row 0
    "2",     "4",     "6",    "8",     "0",  "G1",     "G3",  "G5",  // Row 1
    "Q",     "E",     "T",    "U",     "O",  "=",      "G7",  "G9",  // Row 2
    "W",     "R",     "Y",    "I",     "P",  "G6",     "G8",  "G10", // Row 3
    "A",     "D",     "G",    "J",     "L",  "£",      "G12", "G14", // Row 4
    "S",     "F",     "H",    "K",     ";",  "G11",    "G13", "G15", // Row 5
    "Z",     "C",     "B",    "M",     ".",  "SML",    "G17", "G19", // Row 6
    "X",     "V",     "N",    ",",     "/",  "G16",    "G18", "G20", // Row 7
    "SHIFT", "DEL",   "",     "Right", "CR", "RSHIFT", "G22", "G24", // Row 8
    "HOME",  "SPACE", "Down", "BREAK", "",   "G21",    "G23", "G25", // Row 9
};

constexpr const char* kDesktop[] = {
    "SHIFT", "GRAPH", "",    "",      "",     "",      "",    "BREAK", // Row 0
    "Z",     "",      "DEL", "A",     "Q",    "W",     "1",   "2",     // Row 1
    "C",     "X",     "S",   "D",     "E",    "R",     "3",   "4",     // Row 2
    "B",     "V",     "F",   "G",     "T",    "Y",     "5",   "6",     // Row 3
    "",      "N",     "H",   "J",     "U",    "I",     "7",   "8",     // Row 4
    "M",     ",",     "K",   "L",     "O",    "P",     "9",   "0",     // Row 5
    ".",     "/",     ";",   ":",     "@",    "[",     "-",   "^",     // Row 6
    "?",     "",      "]",   "CR",    "Down", "Right", "\\",  "HOME",  // Row 7
    "KP0",   "KP00",  "KP1", "KP2",   "KP4",  "KP5",   "KP7", "KP8",   // Row 8
    "KP.",   "",      "KP3", "SPACE", "KP6",  "KP-",   "KP9", "KP+",   // Row 9
};

constexpr const char* kDirections[] = {"Up", "Down", "Left", "Right", "Fire 1", "Fire 2"};

// The MZ-1500's keycaps, from a photograph of the machine (Wikimedia Commons, MZ-1500.jpg). The matrix and the names of
// the controls are the MZ-700's. The caps' kana are left out: the interface's font has no Japanese.
struct JapaneseCap {
  const char *name, *main, *shifted;
};
constexpr JapaneseCap kJapaneseCaps[] = {
    {"1", "1", "!"}, {"2", "2", "\""}, {"3", "3", "#"}, {"4", "4", "$"}, {"5", "5", "%"}, {"6", "6", "&"},
    {"7", "7", "'"}, {"8", "8", "("}, {"9", "9", ")"}, {"0", "0", "π"}, {"-", "-", "¥"}, {"^", "+", "£"},
    {"\\", "*", "\\"}, {"Q", "Q", ""}, {"W", "W", ""}, {"E", "E", ""}, {"R", "R", ""}, {"T", "T", ""}, {"Y", "Y", ""},
    {"U", "U", ""}, {"I", "I", ""}, {"O", "O", ""}, {"P", "P", ""}, {"@", "@", ""}, {"[", "(", "↑"}, {"_", "=", ""},
    {"A", "A", ""}, {"S", "S", ""}, {"D", "D", ""}, {"F", "F", ""}, {"G", "G", ""}, {"H", "H", ""}, {"J", "J", ""},
    {"K", "K", ""}, {"L", "L", ""}, {";", ";", ""}, {":", ":", ""}, {"]", ")", "↓"}, {"Z", "Z", ""}, {"X", "X", ""},
    {"C", "C", ""}, {"V", "V", ""}, {"B", "B", ""}, {"N", "N", ""}, {"M", "M", ""}, {",", ",", "<"}, {".", ".", ">"},
    {"/", "/", "←"}, {"?", "?", "→"},
};

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller, const std::string& model)
    : japanese_(model == "MZ-1500"), grid_(model == "MZ-80K"),
      colour_(japanese_ || model == "MZ-800" || model.starts_with("MZ-700")) {
  const auto* matrix = colour_ ? kColour : grid_ ? kGrid : kDesktop;
  for (std::size_t index = 0; index < buttons_.size(); ++index) {
    const std::string legend = japanese_ && index == 5 ? "KANA" : matrix[index];
    buttons_[index] = legend.empty() ? -1 : static_cast<int>(controller.add_button("Key " + legend, "Keyboard"));
  }
  if (colour_) {
    for (int player = 0; player < 2; ++player) {
      const auto prefix = "P" + std::to_string(player + 1);
      for (int button = 0; button < 6; ++button) {
        sticks_[player * 6 + button] = controller.add_button(prefix + " " + kDirections[button], prefix);
      }
    }
  }
}

void Keyboard::sample(const emu::InputFrame& input) {
  rows_.fill(0xff);
  for (std::size_t index = 0; index < buttons_.size(); ++index) {
    if (buttons_[index] >= 0 && input.pressed(static_cast<std::size_t>(buttons_[index]))) {
      rows_[index / 8] &= ~(1 << (index % 8));
    }
  }
  joystick_ = 0;
  pins_.fill(0xff);
  if (colour_) {
    // MAME's JOY mapping is digital. Share the four direction pins
    // between the sticks and use the spare row 9 contacts for triggers.
    for (int player = 0; player < 2; ++player) {
      for (int button = 0; button < 6; ++button) {
        if (input.pressed(sticks_[player * 6 + button])) {
          pins_[player] &= static_cast<std::uint8_t>(~(1 << button));
          if (button < 4) {
            joystick_ |= 2 << button;
          } else {
            rows_[9] &= ~(1 << player);
            if (button == 5) {
              rows_[9] &= ~4;
            }
          }
        }
      }
    }
  }
}

std::vector<emu::KeyboardRow> Keyboard::layout() const {
  // The graphic pad is part of the 80K grid. On the A it gives way to a numeric pad.
  // MZ-700 Owner's Manual p.117. The editing pair sits above the cursor diamond.
  const char* rows = colour_ ? "F1 F2 F3 F4 F5 #9 INST DEL\n"
                               "GRAPH 1 2 3 4 5 6 7 8 9 0 - ^ \\ BREAK\n"
                               "ALPHA Q W E R T Y U I O P @ [ £ _ #2 Up\n"
                               "CTRL A S D F G H J K L ; : ] CR #1 Left Right\n"
                               "SHIFT Z X C V B N M , . / ? SHIFT #2 Down\n"
                               "#4 SPACE"
                     : grid_ ? "1 2 3 4 5 6 7 8 9 0 - G1 G2 G3 G4 G5\n"
                               "Q W E R T Y U I O P = G6 G7 G8 G9 G10\n"
                               "A S D F G H J K L ; £ G11 G12 G13 G14 G15\n"
                               "Z X C V B N M , . / SML G16 G17 G18 G19 G20\n"
                               "SHIFT HOME DEL SPACE Right Down CR BREAK RSHIFT G21 G22 G23 G24 G25"
                             : "1 2 3 4 5 6 7 8 9 0 - ^ \\ BREAK KP7 KP8 KP9 KP-\n"
                               "Q W E R T Y U I O P @ [ HOME DEL KP4 KP5 KP6 KP+\n"
                               "A S D F G H J K L ; : ] CR KP1 KP2 KP3\n"
                               "SHIFT Z X C V B N M , . / ? SHIFT KP0 KP00 KP.\n"
                               "GRAPH SPACE Right Down";
  std::vector<emu::KeyboardRow> result;
  std::istringstream keyboard(rows);
  std::string line;
  while (std::getline(keyboard, line)) {
    auto& row = result.emplace_back();
    std::istringstream labels(line);
    std::string label;
    while (labels >> label) {
      auto& key = row.keys.emplace_back();
      if (label.starts_with('#')) {
        key.width = static_cast<float>(label[1] - '0');
        continue;
      }
      if (japanese_ && label == "£") {
        label = "KANA";
      }
      key.control = "Key " + label;
      key.label = label.starts_with("KP") ? label.substr(2) : label;
      key.sticky = label == "SHIFT" || label == "RSHIFT" || label == "CTRL";
      key.modifier = key.sticky || label == "GRAPH" || label == "ALPHA";
      const bool function = label.size() == 2 && label[0] == 'F';
      key.accent = function || label == "INST" || label == "DEL";
      if (label == ":") {
        key.alt = "*";
      } else if (label == ";") {
        key.alt = "+";
      } else if (label == "INST") {
        key.alt = "CLR";
      } else if (label == "DEL") {
        key.alt = grid_ || !colour_ ? "INS" : "HOME";
      }
      if (label == "SPACE") {
        key.width = grid_ ? 3.0f : 8.0f;
      } else if (key.sticky || label == "CR" || function || label == "ALPHA" || label == "BREAK") {
        key.width = grid_ ? 1.0f : label == "SHIFT" ? 2.0f : 1.5f;
      }
      if (japanese_) {
        using Place = emu::KeyLegend::Place;
        const auto* cap = std::find_if(std::begin(kJapaneseCaps), std::end(kJapaneseCaps),
                                       [&](const JapaneseCap& candidate) { return label == candidate.name; });
        if (cap != std::end(kJapaneseCaps)) {
          key.label = cap->main;
          key.legends = {{Place::Main, cap->main}};
          if (*cap->shifted != 0) {
            key.legends.push_back({Place::Top, cap->shifted});
          }
        } else if (label == "KANA") {
          key.modifier = true;
        }
      }
    }
  }
  return result;
}

std::map<std::string, std::string> Keyboard::bindings() {
  std::map<std::string, std::string> bindings{{"Key RSHIFT", "Right Shift"},
                                              {"Key KP0", "Keypad 0"},
                                              {"Key KP1", "Keypad 1"},
                                              {"Key KP2", "Keypad 2"},
                                              {"Key KP3", "Keypad 3"},
                                              {"Key KP4", "Keypad 4"},
                                              {"Key KP5", "Keypad 5"},
                                              {"Key KP6", "Keypad 6"},
                                              {"Key KP7", "Keypad 7"},
                                              {"Key KP8", "Keypad 8"},
                                              {"Key KP9", "Keypad 9"},
                                              {"Key KP00", "Keypad Enter"},
                                              {"Key KP.", "Keypad ."},
                                              {"Key KP+", "Keypad +"},
                                              {"Key KP-", "Keypad -"},
                                              {"Key G1", "Left Alt+1"},
                                              {"Key G2", "Left Alt+2"},
                                              {"Key G3", "Left Alt+3"},
                                              {"Key G4", "Left Alt+4"},
                                              {"Key G5", "Left Alt+5"},
                                              {"Key G6", "Left Alt+Q"},
                                              {"Key G7", "Left Alt+W"},
                                              {"Key G8", "Left Alt+E"},
                                              {"Key G9", "Left Alt+R"},
                                              {"Key G10", "Left Alt+T"},
                                              {"Key G11", "Left Alt+A"},
                                              {"Key G12", "Left Alt+S"},
                                              {"Key G13", "Left Alt+D"},
                                              {"Key G14", "Left Alt+F"},
                                              {"Key G15", "Left Alt+G"},
                                              {"Key G16", "Left Alt+Z"},
                                              {"Key G17", "Left Alt+X"},
                                              {"Key G18", "Left Alt+C"},
                                              {"Key G19", "Left Alt+V"},
                                              {"Key G20", "Left Alt+B"},
                                              {"Key G21", "Left Alt+6"},
                                              {"Key G22", "Left Alt+7"},
                                              {"Key G23", "Left Alt+8"},
                                              {"Key G24", "Left Alt+9"},
                                              {"Key G25", "Left Alt+0"},
                                              {"Key CR", "Return"},
                                              {"Key SPACE", "Space"},
                                              {"Key SHIFT", "Left Shift, Right Shift"},
                                              {"Key CTRL", "Left Ctrl, Right Ctrl"},
                                              {"Key GRAPH", "Left Alt"},
                                              {"Key ALPHA", "Tab"},
                                              {"Key BREAK", "Escape"},
                                              {"Key INST", "Insert"},
                                              {"Key DEL", "Backspace, Delete"},
                                              {"Key HOME", "Home"},
                                              {"Key :", "'"},
                                              {"Key ^", "="},
                                              {"Key @", "["},
                                              {"Key [", "]"},
                                              {"Key ]", "\\"},
                                              {"Key KANA", "`"},
                                              {"Key £", "`"},
                                              {"Key ?", "End"},
                                              {"Key _", "PageUp"},
                                              {"Key \\", "PageDown"},
                                              {"Key SML", "CapsLock"},
                                              {"Key =", "="}};
  for (char label : std::string("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-;.,/")) {
    bindings[std::string("Key ") + label] = std::string(1, label);
  }
  for (const std::string label : {"Up", "Down", "Left", "Right", "F1", "F2", "F3", "F4", "F5"}) {
    bindings["Key " + label] = label;
  }
  return bindings;
}

} // namespace vitrine::cores::mz
