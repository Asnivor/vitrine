// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Antoine Mine
// Derived from: MAME src/mame/thomson/thomson.cpp (keyboard and game inputs)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/thomson/keyboard.h"

#include <sstream>

namespace vitrine::cores::thomson {
namespace {
// MAME to7_keyboard, bit 0 first. MO adds BASIC beside Shift on line zero.
constexpr const char* kContacts[] = {
    "Shift",   "BASIC",  "",     "",  "",     "",       "",  "",      "W", "Up", "C",      "Clear", "Enter",
    "Control", "Accent", "Stop", "X", "Left", "V",      "Q", "*",     "A", "+",  "1",      "Space", "Down",
    "B",       "S",      "/",    "Z", "-",    "2",      "@", "Right", "M", "D",  "P",      "E",     "0",
    "3",       ".",      "Home", "L", "F",    "O",      "R", "9",     "4", ",",  "Insert", "K",     "G",
    "I",       "T",      "8",    "5", "N",    "Delete", "J", "H",     "U", "Y",  "7",      "6"};
constexpr const char* kStick[] = {"Up", "Down", "Left", "Right", "Fire", "Fire 2"};
} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller, Model model) : model_(model) {
  auto matrix = std::to_array(kContacts);
  if (model == Model::Mo5e) {
    // Export wiring (MAME mo5e PORT_MODIFY).
    matrix[8] = "Z";
    matrix[19] = "A";
    matrix[21] = "Q";
    matrix[29] = "W";
    matrix[32] = ".";
    matrix[34] = "@";
    matrix[40] = ",";
    matrix[48] = "M";
  } else if (model != Model::Mo5) {
    matrix[1] = "";
  }
  for (std::size_t i = 0; i < contacts_.size(); ++i) {
    const std::string key = matrix[i];
    contacts_[i] = key.empty() ? -1 : static_cast<int>(controller.add_button("Key " + key, "Keyboard"));
  }
  for (int i = 0; i < 12; ++i) {
    const std::string player = i < 6 ? "P1" : "P2";
    sticks_[i] = controller.add_button(player + " " + kStick[i % 6], player);
  }
  pen_x_ = controller.add_axis("Pen X", {0, 383, 192}, "Light Pen");
  pen_y_ = controller.add_axis("Pen Y", {0, 239, 120}, "Light Pen");
  pen_button_ = controller.add_button("Pen On Screen", "Light Pen");
}

void Keyboard::sample(const emu::InputFrame& input, Machine& machine) const {
  machine.keys_.fill(0xff);
  for (std::size_t i = 0; i < contacts_.size(); ++i) {
    if (contacts_[i] >= 0 && input.pressed(static_cast<std::size_t>(contacts_[i]))) {
      machine.keys_[i / 8] &= ~(1 << (i % 8));
    }
  }
  machine.directions_ = 0xff;
  machine.buttons_ = 0xcc;
  for (int player = 0; player < 2; ++player) {
    for (int direction = 0; direction < 4; ++direction) {
      if (input.pressed(sticks_[player * 6 + direction])) {
        machine.directions_ &= ~(1 << (player * 4 + direction));
      }
    }
    if (input.pressed(sticks_[player * 6 + 4])) {
      machine.buttons_ &= ~(0x40 << player);
    }
    if (input.pressed(sticks_[player * 6 + 5])) {
      machine.buttons_ &= ~(4 << player);
    }
  }
  // A joystick cannot close both ends of one axis (MAME to7_game_porta_in).
  for (const int axis : {0x03, 0x0c, 0x30, 0xc0}) {
    if ((machine.directions_ & axis) == 0) {
      machine.directions_ |= static_cast<std::uint8_t>(axis);
    }
  }
  machine.pen_x_ = input.axis(pen_x_) - 32;
  machine.pen_y_ = input.axis(pen_y_) - 20;
  machine.pen_button_ = input.pressed(pen_button_);
}

std::vector<emu::KeyboardRow> Keyboard::layout() const {
  const bool exported = model_ == Model::Mo5e;
  // Le guide du TO7-70, p.22. The centre of the cursor diamond is
  // between the two vertical arrows. MO adds the BASIC modifier.
  std::string rows = "Stop 1 2 3 4 5 6 7 8 9 0 - + Accent Up\n";
  rows += exported ? "Control Q W E R T Y U I O P / Home Left Right\n"
                     "Clear A S D F G H J K L @ Enter Down\n"
                     "Shift Z X C V B N M , . * Shift Insert Delete\n"
                   : "Control A Z E R T Y U I O P / Home Left Right\n"
                     "Clear Q S D F G H J K L M Enter Down\n"
                     "Shift W X C V B N , . @ * Shift Insert Delete\n";
  rows += exported || model_ == Model::Mo5 ? "BASIC Space" : "Space";
  const std::map<std::string, std::string> legends = {{"Control", exported ? "CTRL" : "CNT"},
                                                      {"Accent", "ACC"},
                                                      {"Clear", exported ? "CLS" : "RAZ"},
                                                      {"Enter", exported ? "ENTER" : "ENTREE"},
                                                      {"Stop", "STOP"},
                                                      {"Shift", "^"},
                                                      {"Insert", "INS"},
                                                      {"Delete", exported ? "DEL" : "EFF"},
                                                      {"Space", "SPACE"},
                                                      {"Up", "\u2191"},
                                                      {"Down", "\u2193"},
                                                      {"Left", "\u2190"},
                                                      {"Right", "\u2192"},
                                                      {"Home", "\u21a9"}};
  const std::map<std::string, std::string> shifted = {
      {"1", "!"}, {"2", "\""}, {"3", "#"}, {"4", "$"}, {"5", "%"}, {"6", "&"}, {"7", "'"}, {"8", "("}, {"9", ")"},
      {"0", "`"}, {"-", "="},  {"+", ";"}, {"/", "?"}, {"*", ":"}, {",", "<"}, {".", ">"}, {"@", "^"}};
  std::vector<emu::KeyboardRow> result;
  std::istringstream keyboard(rows);
  std::string line;
  while (std::getline(keyboard, line)) {
    auto& row = result.emplace_back();
    std::istringstream labels(line);
    std::string label;
    while (labels >> label) {
      auto& key = row.keys.emplace_back();
      key.control = "Key " + label;
      key.label = legends.contains(label) ? legends.at(label) : label;
      if (shifted.contains(label)) {
        key.alt = shifted.at(label);
      }
      key.sticky = label == "Shift" || label == "Control" || label == "BASIC";
      key.modifier = key.sticky || label == "Accent";
      key.accent = label == "Stop";
      if (label == "Space") {
        row.indent = row.keys.size() == 1 ? 3.5f : 2.0f;
        key.width = 8.0f;
      } else if (label == "Enter" || (label == "Shift" && row.keys.size() == 1)) {
        key.width = 2.0f;
      } else if (label == "Up" || label == "Down") {
        key.width = 2.0f;
      } else if (label == "Clear" || label == "Control" || label == "Home" || label == "Shift" || label == "BASIC") {
        key.width = 1.5f;
      }
    }
  }
  return result;
}

std::map<std::string, std::string> Keyboard::bindings() {
  std::map<std::string, std::string> result;
  for (const std::string label : kContacts) {
    if (!label.empty()) {
      result["Key " + label] = label;
    }
  }
  result["Pen On Screen"] = "Mouse Left";
  result["Key Enter"] = "Return";
  result["Key Shift"] = "Left Shift, Right Shift";
  result["Key Control"] = "Left Control";
  result["Key BASIC"] = "Right Control";
  result["Key Stop"] = "Tab";
  result["Key Clear"] = "Escape";
  result["Key Accent"] = "End";
  result["Key Delete"] = "Backspace, Delete";
  result["Key *"] = "'";
  result["Key +"] = "=";
  result["Key @"] = "[";
  for (int i = 0; i < 12; ++i) {
    const std::string player = i < 6 ? "1" : "2";
    result["P" + player + " " + kStick[i % 6]] = "Pad" + player + " " +
                                                 (i % 6 == 4   ? "A"
                                                  : i % 6 == 5 ? "B"
                                                               : kStick[i % 6]);
  }
  return result;
}
} // namespace vitrine::cores::thomson
