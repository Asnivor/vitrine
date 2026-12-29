// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Antoine Mine
// Derived from: MAME @ db241df3f0 src/mame/thomson/thomson.cpp and to_kbd.cpp (keyboard and game inputs)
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
constexpr const char* kTo8[] = {
    "F2",   "6", "Y", "H", "Up",     "Right",  "Home",    "N", "F3",      "5", "T", "G", "=",   "Left", "Insert", "B",
    "F4",   "4", "R", "F", "Accent", "KP1",    "Delete",  "V", "F5",      "3", "E", "D", "KP7", "KP4",  "KP0",    "C",
    "F1",   "2", "Z", "S", "KP8",    "KP2",    "KP.",     "X", "#",       "1", "A", "Q", "[",   "KP5",  "KP6",    "W",
    "Stop", "7", "U", "J", "Space",  "KP9",    "KPEnter", ",", "Control", "8", "I", "K", "$",   "Down", "]",      ";",
    "Caps", "9", "O", "L", "-",      "\u00f9", "Enter",   ":", "Shift",   "0", "P", "M", ")",   "^",    "KP3",    ">"};
constexpr const char* kMo6[] = {
    "N",    ",",    ";",     "#",     "Space", "X", "W",      "Shift", "Delete", "Insert", ">",       "Right",
    "Down", "Left", "Up",    "BASIC", "J",     "K", "L",      "M",     "B",      "V",      "C",       "Caps",
    "H",    "G",    "F",     "D",     "S",     "Q", "Home",   "F1",    "U",      "I",      "O",       "P",
    ":",    "$",    "Enter", "F2",    "Y",     "T", "R",      "E",     "Z",      "A",      "Control", "F3",
    "7",    "8",    "9",     "0",     "-",     "=", "Accent", "F4",    "6",      "5",      "4",       "3",
    "2",    "1",    "Stop",  "F5",    "[",     "]", ")",      "^",     "\u00f9"};
constexpr const char* kPc128[] = {
    "N",    "M",    ",",     "[",     "Space", "X", "Z",      "Shift",  "Delete", "Insert", "-",       "Right",
    "Down", "Left", "Up",    "BASIC", "J",     "K", "L",      "\u00d1", "B",      "V",      "C",       "Caps",
    "H",    "G",    "F",     "D",     "S",     "A", "Home",   "F1",     "U",      "I",      "O",       "P",
    ".",    "+",    "Enter", "F2",    "Y",     "T", "R",      "E",      "W",      "Q",      "Control", "F3",
    "7",    "8",    "9",     "0",     "'",     "]", "Accent", "F4",     "6",      "5",      "4",       "3",
    "2",    "1",    "Stop",  "F5",    ">",     "#", "\u00e7", "\u00bf", "\u00a1"};
constexpr const char* kMo5nr[] = {
    "N",    ",",  ".",      "@", "Space", "X", "W", "Shift",   "Delete", "Insert", "Home", "Right", "Down",
    "Left", "Up", "BASIC",  "J", "K",     "L", "M", "B",       "V",      "C",      "",     "H",     "G",
    "F",    "D",  "S",      "Q", "Clear", "",  "U", "I",       "O",      "P",      "/",    "*",     "Enter",
    "",     "Y",  "T",      "R", "E",     "Z", "A", "Control", "",       "7",      "8",    "9",     "0",
    "-",    "+",  "Accent", "",  "6",     "5", "4", "3",       "2",      "1",      "Stop", ""};
constexpr const char* kStick[] = {"Up", "Down", "Left", "Right", "Fire", "Fire 2"};
} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller, Model model) : model_(model) {
  std::array<const char*, 80> matrix{};
  const auto assign = [&](auto& keys) { std::copy(std::begin(keys), std::end(keys), matrix.begin()); };
  if (model == Model::Mo6) {
    assign(kMo6);
  } else if (model == Model::Pc128) {
    assign(kPc128);
  } else if (model == Model::Mo5nr) {
    assign(kMo5nr);
  } else if (model >= Model::To8) {
    assign(kTo8);
  } else {
    assign(kContacts);
  }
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
  } else if (model < Model::Mo5) {
    matrix[1] = "";
  }
  for (std::size_t i = 0; i < contacts_.size(); ++i) {
    const std::string key = matrix[i] ? matrix[i] : "";
    contacts_[i] = key.empty() ? -1 : static_cast<int>(controller.add_button("Key " + key, "Keyboard"));
  }
  for (int i = 0; i < 12; ++i) {
    const std::string player = i < 6 ? "P1" : "P2";
    sticks_[i] = controller.add_button(player + " " + kStick[i % 6], player);
  }
  if (model >= Model::To8 && model <= Model::To9p) {
    mouse_x_ = controller.add_axis("Mouse X", {-127, 127, 0}, "Mouse");
    mouse_y_ = controller.add_axis("Mouse Y", {-127, 127, 0}, "Mouse");
    mouse_left_ = controller.add_button("Mouse Left", "Mouse");
    mouse_right_ = controller.add_button("Mouse Right", "Mouse");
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
  if (machine.enhanced() && !machine.mo()) {
    machine.motion_x_ = input.axis(mouse_x_);
    machine.motion_y_ = input.axis(mouse_y_);
    machine.link_.buttons_ = (input.pressed(mouse_left_) ? 1 : 0) | (input.pressed(mouse_right_) ? 4 : 0);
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
  std::map<std::string, std::string> shifted = {{"1", "!"}, {"2", "\""}, {"3", "#"}, {"4", "$"}, {"5", "%"}, {"6", "&"},
                                                {"7", "'"}, {"8", "("},  {"9", ")"}, {"0", "`"}, {"-", "="}, {"+", ";"},
                                                {"/", "?"}, {"*", ":"},  {",", "<"}, {".", ">"}, {"@", "^"}};
  if (model_ >= Model::To8 && model_ != Model::Mo5nr) {
    const bool pad = model_ < Model::Mo6;
    rows = "F1 F2 F3 F4 F5 Stop Accent Home Insert Delete\n";
    shifted = {{"1", "*"}, {"2", "é"}, {"3", "\""}, {"4", "'"},  {"5", "("}, {"6", "_"}, {"7", "è"}, {"8", "!"},
               {"9", "ç"}, {"0", "à"}, {"=", "+"},  {"-", "\\"}, {")", "°"}, {"^", "¨"}, {"$", "&"}, {"ù", "%"},
               {"[", "{"}, {"]", "}"}, {",", "?"},  {";", "."},  {":", "/"}, {">", "<"}, {"#", "@"}};
    if (model_ == Model::Pc128) {
      rows += "1 2 3 4 5 6 7 8 9 0 ' + #\nControl Q W E R T Y U I O P [ ] Up\nCaps A S D F G H J K L Ñ ç Enter Left "
              "Right\nShift > Z X C V B N M , . - Shift Down\nBASIC Space ¿ ¡";
      shifted = {{"1", "!"}, {"2", "\""}, {"3", "§"}, {"4", "$"}, {"5", "%"}, {"6", "&"}, {"7", "/"}, {"8", "("},
                 {"9", ")"}, {"0", "="},  {"'", "£"}, {"+", "*"}, {"#", "↑"}, {"[", "{"}, {"]", "}"}, {"ç", "?"},
                 {">", "<"}, {",", ";"},  {".", ":"}, {"-", "_"}, {"¿", "@"}, {"¡", "¨"}};
    } else {
      rows += "1 2 3 4 5 6 7 8 9 0 ) - =";
      rows += pad ? " KP7 KP8 KP9\n" : "\n";
      rows += "Control A Z E R T Y U I O P ^ $ Up";
      rows += pad ? " KP4 KP5 KP6\n" : "\n";
      rows += "Caps Q S D F G H J K L M ù Enter Left Right";
      rows += pad ? " KP1 KP2 KP3\n" : "\n";
      rows += "Shift > W X C V B N , ; : # Shift Down";
      rows += pad ? " KP0 KP. KPEnter\nSpace [ ]" : "\nBASIC Space [ ]";
    }
    for (int i = 1; i <= 5; ++i) {
      shifted["F" + std::to_string(i)] = "F" + std::to_string(i + 5);
    }
  }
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
      if (label.starts_with("KP")) {
        key.label = label == "KPEnter" ? "ENT" : label.substr(2);
      }
      if (shifted.contains(label)) {
        key.alt = shifted.at(label);
        if (model_ >= Model::To8 && model_ <= Model::To9p && label.size() == 1 && label[0] >= '0' && label[0] <= '9') {
          std::swap(key.label, key.alt);
        }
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
  for (const std::string label : kTo8) {
    result["Key " + label] = label.starts_with("KP") ? "Keypad " + label.substr(2) : label;
  }
  result["Key Caps"] = "CapsLock";
  result["Key #"] = "`";
  result["Key :"] = "/";
  result["Key ù"] = "'";
  result["Key ^"] = "[";
  result["Key $"] = "]";
  result["Key )"] = "Backslash";
  result["Key ["] = "PageUp";
  result["Key ]"] = "PageDown";
  result["Key >"] = "NonUSBackslash";
  result["Key Ñ"] = ";";
  result["Key ç"] = "Keypad /";
  result["Key ¿"] = "/";
  result["Key ¡"] = "Keypad *";
  result["Key '"] = "'";
  result["Mouse Left"] = "Mouse Left";
  result["Mouse Right"] = "Mouse Right";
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
