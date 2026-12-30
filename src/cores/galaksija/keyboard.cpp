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
  // The rows as a photograph of the machine has them (Wikimedia Commons, "Desktop computer GALAKSIJA, 1983.jpg"). The
  // two shift keys, whose caps are blank, close the same contact.
  const auto add = [](emu::KeyboardRow& row, std::size_t contact) {
    const Contact& c = kContacts[contact];
    row.keys.push_back(key(c.name, c.label, c.alt));
  };
  constexpr std::size_t kContactA = 1, kContact0 = 32, kSemicolon = 42, kColon = 43, kComma = 44, kEquals = 45,
                        kStop = 46, kSlash = 47;
  const auto letters = [&](emu::KeyboardRow& row, std::string_view keys) {
    for (const char letter : keys) {
      add(row, kContactA + static_cast<std::size_t>(letter - 'A'));
    }
  };
  std::vector<emu::KeyboardRow> rows(5);
  rows[0].indent = 0.5f;
  for (std::size_t digit = 1; digit <= 9; ++digit) {
    add(rows[0], kContact0 + digit);
  }
  add(rows[0], kContact0);
  add(rows[0], kColon);
  add(rows[0], kEquals);
  rows[0].keys.push_back(special("Key Break", "BRK", 1.0f));
  rows[1].keys.push_back(key("Key Up", "UP", ""));
  letters(rows[1], "QWERTYUIOP");
  rows[1].keys.push_back(key("Key Left", "LEFT", ""));
  rows[1].keys.push_back(key("Key Right", "RIGHT", ""));
  rows[1].keys.push_back(special("Key Delete", "DEL", 1.0f));
  rows[2].indent = 0.25f;
  rows[2].keys.push_back(key("Key Down", "DOWN", ""));
  letters(rows[2], "ASDFGHJKL");
  add(rows[2], kSemicolon);
  rows[2].keys.push_back(special("Key Enter", "ENTER", 2.0f));
  rows[2].keys.push_back(special("Key List", "STOP LIST", 1.0f));
  rows[3].indent = 0.75f;
  rows[3].keys.push_back(special("Key Shift", "SHIFT", 1.0f, true));
  letters(rows[3], "ZXCVBNM");
  add(rows[3], kComma);
  add(rows[3], kStop);
  add(rows[3], kSlash);
  rows[3].keys.push_back(special("Key Repeat", "REPT", 1.0f));
  rows[3].keys.push_back(special("Key Shift", "SHIFT", 1.0f, true));
  rows[4].indent = 3.25f;
  rows[4].keys.push_back(key("Key Space", "SPACE", "", 8.0f));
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
