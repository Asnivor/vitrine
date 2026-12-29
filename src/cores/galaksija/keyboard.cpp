// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Krzysztof Strzecha, Miodrag Milanovic
// Derived from: MAME @ db241df3f0 galaxy.cpp and src/lib/formats/gtp_cas.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/galaksija/keyboard.h"

namespace vitrine::cores::galaksija {
namespace {

using emu::KeyCap;

// The contact each key is wired to, from MAME's galaxy.cpp INPUT_PORTS: LINE0..LINE6, bit 0..7,
// mapped to contact = line*8 + bit. Contact 0 is the cassette input.
struct Contact {
  const char* name;
  const char* label;
  const char* alt;
};

constexpr Contact kContacts[] = {
    {"", "", ""},          // 0: cassette input, not a key
    {"Key A", "A", ""},    {"Key B", "B", ""},    {"Key C", "C", ""},    {"Key D", "D", ""},
    {"Key E", "E", ""},    {"Key F", "F", ""},    {"Key G", "G", ""},    // LINE0 bits 1..7
    {"Key H", "H", ""},    {"Key I", "I", ""},    {"Key J", "J", ""},    {"Key K", "K", ""},
    {"Key L", "L", ""},    {"Key M", "M", ""},    {"Key N", "N", ""},    {"Key O", "O", ""},    // LINE1
    {"Key P", "P", ""},    {"Key Q", "Q", ""},    {"Key R", "R", ""},    {"Key S", "S", ""},
    {"Key T", "T", ""},    {"Key U", "U", ""},    {"Key V", "V", ""},    {"Key W", "W", ""},    // LINE2
    {"Key X", "X", ""},    {"Key Y", "Y", ""},    {"Key Z", "Z", ""},    {"Key Up", "UP", ""},
    {"Key Down", "DOWN", ""}, {"Key Left", "LEFT", ""}, {"Key Right", "RIGHT", ""},
    {"Key Space", "SPACE", ""},                                                               // LINE3
    {"Key 0", "0", "_"},   {"Key 1", "1", "!"},   {"Key 2", "2", "\""},  {"Key 3", "3", "#"},
    {"Key 4", "4", "$"},   {"Key 5", "5", "%"},   {"Key 6", "6", "&"},   {"Key 7", "7", "'"},   // LINE4
    {"Key 8", "8", "("},   {"Key 9", "9", ")"},   {"Key ;", ";", "+"},   {"Key :", ":", "*"},
    {"Key ,", ",", "<"},   {"Key =", "=", "-"},   {"Key .", ".", ">"},   {"Key /", "/", "?"},   // LINE5
    {"Key Enter", "ENTER", ""}, {"Key Break", "BREAK", ""}, {"Key Repeat", "REPEAT", ""},
    {"Key Delete", "DELETE", ""}, {"Key List", "LIST", ""}, {"Key Shift", "SHIFT", ""},
    {"", "", ""}, {"", "", ""},                                                               // LINE6
};

KeyCap key(const char* control, const char* label, const char* alt, float width = 1.0f) {
  KeyCap cap;
  cap.control = control;
  cap.label = label;
  cap.alt = alt ? alt : "";
  cap.width = width;
  return cap;
}

KeyCap special(const char* control, const char* label, float width, bool sticky = false) {
  KeyCap cap = key(control, label, "", width);
  cap.modifier = true;
  cap.sticky = sticky;
  return cap;
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller) {
  buttons_.fill(-1);
  for (std::size_t contact = 1; contact < std::size(kContacts); ++contact) {
    const auto& entry = kContacts[contact];
    if (entry.name[0] != '\0') {
      buttons_[contact] = static_cast<int>(controller.add_button(entry.name, "Keyboard"));
    }
  }
}

void Keyboard::sample(const emu::InputFrame& input) {
  keys_.fill(false);
  for (std::size_t contact = 1; contact < std::size(kContacts); ++contact) {
    if (buttons_[contact] >= 0) {
      keys_[contact] = input.pressed(static_cast<std::size_t>(buttons_[contact]));
    }
  }
}

std::vector<emu::KeyboardRow> Keyboard::layout() const {
  // The physical rows, left to right as on the machine: the four rows of the main block (with the
  // one SHIFT at the left of the bottom one) and the special keys along the lowest row. The
  // keyboard is the machine's small 53-key one; the arrow keys sit with the editing keys.
  std::vector<emu::KeyboardRow> rows(5);
  // Row 0: 1 2 3 4 5 6 7 8 9 0
  for (int digit = 1; digit <= 9; ++digit) {
    const Contact& c = kContacts[static_cast<std::size_t>(32 + digit)]; // contacts 33..41: 1..9
    rows[0].keys.push_back(key(c.name, c.label, c.alt));
  }
  rows[0].keys.push_back(key(kContacts[32].name, kContacts[32].label, kContacts[32].alt)); // 0
  // Row 1: Q W E R T Y U I O P
  for (char letter : std::string("QWERTYUIOP")) {
    const char* name = nullptr;
    const char* label = nullptr;
    for (const auto& c : kContacts) {
      if (c.name[0] != '\0' && c.name[4] == letter && c.name[3] == ' ') {
        name = c.name;
        label = c.label;
        break;
      }
    }
    rows[1].keys.push_back(key(name, label, ""));
  }
  // Row 2: A S D F G H J K L ; :
  for (char letter : std::string("ASDFGHJKL")) {
    const char* name = nullptr;
    const char* label = nullptr;
    for (const auto& c : kContacts) {
      if (c.name[0] != '\0' && c.name[4] == letter && c.name[3] == ' ') {
        name = c.name;
        label = c.label;
        break;
      }
    }
    rows[2].keys.push_back(key(name, label, ""));
  }
  for (int contact : {42, 43}) { // ; and :
    const Contact& c = kContacts[contact];
    rows[2].keys.push_back(key(c.name, c.label, c.alt));
  }
  // Row 3: SHIFT Z X C V B N M , = . /
  rows[3].keys.push_back(special("Key Shift", "SHIFT", 1.5f, true));
  for (char letter : std::string("ZXCVBNM")) {
    const char* name = nullptr;
    const char* label = nullptr;
    for (const auto& c : kContacts) {
      if (c.name[0] != '\0' && c.name[4] == letter && c.name[3] == ' ') {
        name = c.name;
        label = c.label;
        break;
      }
    }
    rows[3].keys.push_back(key(name, label, ""));
  }
  for (int contact : {44, 45, 46, 47}) { // , = . /
    const Contact& c = kContacts[contact];
    rows[3].keys.push_back(key(c.name, c.label, c.alt));
  }
  // Row 4: the special keys: LIST, SPACE, DELETE, REPEAT, BREAK, ENTER and the arrows.
  rows[4].keys.push_back(special("Key List", "LIST", 1.4f));
  rows[4].keys.push_back(key("Key Space", "SPACE", "", 4.5f));
  rows[4].keys.push_back(special("Key Delete", "DELETE", 1.4f));
  rows[4].keys.push_back(special("Key Repeat", "REPEAT", 1.4f));
  rows[4].keys.push_back(special("Key Break", "BREAK", 1.4f));
  rows[4].keys.push_back(special("Key Enter", "ENTER", 1.8f));
  rows[4].keys.push_back(key("Key Left", "LEFT", ""));
  rows[4].keys.push_back(key("Key Up", "UP", ""));
  rows[4].keys.push_back(key("Key Down", "DOWN", ""));
  rows[4].keys.push_back(key("Key Right", "RIGHT", ""));
  return rows;
}

std::map<std::string, std::string> Keyboard::bindings() {
  std::map<std::string, std::string> out{
      {"Key Enter", "Return"},
      {"Key Space", "Space"},
      {"Key Shift", "Left Shift, Right Shift"},
      {"Key Delete", "Backspace, Delete"},
      {"Key List", "Tab"},
      {"Key Break", "Pause"},
      {"Key Repeat", "Insert"},
      {"Key Up", "Up"},
      {"Key Down", "Down"},
      {"Key Left", "Left"},
      {"Key Right", "Right"},
      {"Key ;", ";"},
      {"Key :", "'"},
      {"Key ,", ","},
      {"Key =", "="},
      {"Key .", "."},
      {"Key /", "/"},
  };
  for (char c = 'A'; c <= 'Z'; ++c) {
    out[std::string("Key ") + c] = std::string(1, c);
  }
  for (char c = '0'; c <= '9'; ++c) {
    out[std::string("Key ") + c] = std::string(1, c);
  }
  return out;
}

} // namespace vitrine::cores::galaksija
