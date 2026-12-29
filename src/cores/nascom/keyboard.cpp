// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Dirk Best, Paul Danials
// Derived from: MAME @ db241df3f0 src/mame/nascom/nascom1.cpp (the KEY.0-KEY.7 keyboard matrix and key legends)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/nascom/keyboard.h"

#include <algorithm>
#include <string_view>

namespace vitrine::cores::nascom {

namespace {

using emu::KeyCap;
using emu::KeyboardRow;
using emu::KeyLegend;
using Place = KeyLegend::Place;

constexpr const char* kPound = "\xC2\xA3";
constexpr const char* kUp = "\xE2\x86\x91";
constexpr const char* kDown = "\xE2\x86\x93";
constexpr const char* kLeft = "\xE2\x86\x90";
constexpr const char* kRight = "\xE2\x86\x92";

// The matrix wiring, from MAME's nascom1/nascom2 input ports: row (KEY.0-KEY.7) and bit 0-6.
// The legend is the Nascom 2 keycap; the Nascom 1 differences are the monitor keys' names.
constexpr const char* kKeys[][7] = {
    // row, bit, control, label, alt, label1, alt1, nascom1, nascom2
    {"Key Backspace", "BACK", "CS", "BACK SPACE", "CLEAR", "1", "1"},
    {"Key Enter", "ENTER", "ESC", "NEW LINE", "", "1", "1"},
    {"Key Minus", "-", "=", nullptr, nullptr, "1", "1"},
    {"Key Ctrl", "CTRL", "", nullptr, nullptr, "0", "1"},
    {"Key Shift", "SHIFT", "", nullptr, nullptr, "1", "1"},
    {"Key At", "@", "", nullptr, nullptr, "1", "1"},
    {"Key H", "H", "", nullptr, nullptr, "1", "1"},
    {"Key B", "B", "", nullptr, nullptr, "1", "1"},
    {"Key 5", "5", "%", nullptr, nullptr, "1", "1"},
    {"Key F", "F", "", nullptr, nullptr, "1", "1"},
    {"Key X", "X", "", nullptr, nullptr, "1", "1"},
    {"Key T", "T", "", nullptr, nullptr, "1", "1"},
    {"Key Up", kUp, "", nullptr, nullptr, "1", "1"},
    {"Key J", "J", "", nullptr, nullptr, "1", "1"},
    {"Key N", "N", "", nullptr, nullptr, "1", "1"},
    {"Key 6", "6", "&", nullptr, nullptr, "1", "1"},
    {"Key D", "D", "", nullptr, nullptr, "1", "1"},
    {"Key Z", "Z", "", nullptr, nullptr, "1", "1"},
    {"Key Y", "Y", "", nullptr, nullptr, "1", "1"},
    {"Key Left", kLeft, "", nullptr, nullptr, "1", "1"},
    {"Key K", "K", "", nullptr, nullptr, "1", "1"},
    {"Key M", "M", "", nullptr, nullptr, "1", "1"},
    {"Key 7", "7", "'", nullptr, nullptr, "1", "1"},
    {"Key E", "E", "", nullptr, nullptr, "1", "1"},
    {"Key S", "S", "", nullptr, nullptr, "1", "1"},
    {"Key U", "U", "", nullptr, nullptr, "1", "1"},
    {"Key Down", kDown, "", nullptr, nullptr, "1", "1"},
    {"Key L", "L", "", nullptr, nullptr, "1", "1"},
    {"Key Comma", ",", "<", nullptr, nullptr, "1", "1"},
    {"Key 8", "8", "(", nullptr, nullptr, "1", "1"},
    {"Key W", "W", "", nullptr, nullptr, "1", "1"},
    {"Key A", "A", "", nullptr, nullptr, "1", "1"},
    {"Key I", "I", "", nullptr, nullptr, "1", "1"},
    {"Key Right", kRight, "", nullptr, nullptr, "1", "1"},
    {"Key Semicolon", ";", "+", nullptr, nullptr, "1", "1"},
    {"Key Period", ".", ">", nullptr, nullptr, "1", "1"},
    {"Key 9", "9", ")", nullptr, nullptr, "1", "1"},
    {"Key 3", "3", kPound, nullptr, nullptr, "1", "1"},
    {"Key Q", "Q", "", nullptr, nullptr, "1", "1"},
    {"Key O", "O", "", nullptr, nullptr, "1", "1"},
    {"Key Colon", ":", "*", nullptr, nullptr, "1", "1"},
    {"Key Slash", "/", "?", nullptr, nullptr, "1", "1"},
    {"Key 0", "0", "^", nullptr, nullptr, "1", "1"},
    {"Key 2", "2", "\"", nullptr, nullptr, "1", "1"},
    {"Key 1", "1", "!", nullptr, nullptr, "1", "1"},
    {"Key P", "P", "", nullptr, nullptr, "1", "1"},
    {"Key Left Bracket", "[", "\\", nullptr, nullptr, "0", "1"},
    {"Key G", "G", "", nullptr, nullptr, "1", "1"},
    {"Key V", "V", "", nullptr, nullptr, "1", "1"},
    {"Key 4", "4", "$", nullptr, nullptr, "1", "1"},
    {"Key C", "C", "", nullptr, nullptr, "1", "1"},
    {"Key Space", "SPACE", "", nullptr, nullptr, "1", "1"},
    {"Key R", "R", "", nullptr, nullptr, "1", "1"},
    {"Key Right Bracket", "]", "_", nullptr, nullptr, "0", "1"},
};
// The table above is in matrix order; fill the row and bit from the same order as MAME's KEY.n.
constexpr const char* kMatrix[8][7] = {
    {"Key Backspace", "Key Enter", "Key Minus", "Key Ctrl", "Key Shift", "Key At", nullptr},
    {"Key H", "Key B", "Key 5", "Key F", "Key X", "Key T", "Key Up"},
    {"Key J", "Key N", "Key 6", "Key D", "Key Z", "Key Y", "Key Left"},
    {"Key K", "Key M", "Key 7", "Key E", "Key S", "Key U", "Key Down"},
    {"Key L", "Key Comma", "Key 8", "Key W", "Key A", "Key I", "Key Right"},
    {"Key Semicolon", "Key Period", "Key 9", "Key 3", "Key Q", "Key O", nullptr},
    {"Key Colon", "Key Slash", "Key 0", "Key 2", "Key 1", "Key P", "Key Left Bracket"},
    {"Key G", "Key V", "Key 4", "Key C", "Key Space", "Key R", "Key Right Bracket"},
};

std::string text_of(const char* value) { return value != nullptr ? value : ""; }

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller, bool nascom2) : nascom2_(nascom2) {
  for (auto& row : button_index_) {
    row.fill(-1);
  }
  for (int row = 0; row < 8; ++row) {
    for (int bit = 0; bit < 7; ++bit) {
      const char* control = kMatrix[row][bit];
      if (control == nullptr) {
        continue;
      }
      const KeyDef def = find(control);
      if (nascom2 ? !def.nascom2 : !def.nascom1) {
        continue;
      }
      button_index_[static_cast<std::size_t>(row)][static_cast<std::size_t>(bit)] =
          static_cast<int>(controller.add_button(def.control, "Keyboard"));
    }
  }
}

Keyboard::KeyDef Keyboard::find(const char* control) const {
  for (const auto& entry : kKeys) {
    if (std::string_view(entry[0]) == control) {
      return KeyDef{0, 0, entry[0], entry[1], entry[2], entry[3], entry[4],
                    entry[5][0] == '1', entry[6][0] == '1'};
    }
  }
  return KeyDef{0, 0, "", "", "", nullptr, nullptr, false, false};
}

void Keyboard::sample(const emu::InputFrame& input) {
  // All keys released: active-low contacts float high, bit 7 reads high.
  rows_.fill(0xFF);
  for (std::size_t row = 0; row < 8; ++row) {
    for (std::size_t bit = 0; bit < 7; ++bit) {
      const int index = button_index_[row][bit];
      if (index >= 0 && input.pressed(static_cast<std::size_t>(index))) {
        rows_[row] = static_cast<std::uint8_t>(rows_[row] & ~(1U << bit));
      }
    }
  }
}

std::vector<KeyboardRow> Keyboard::layout() const {
  const auto cap = [this](const char* control, float width = 1.0f, bool modifier = false, bool sticky = false) {
    const KeyDef def = find(control);
    KeyCap key;
    key.control = def.control;
    key.label = nascom2_ || def.label1 == nullptr ? text_of(def.label) : text_of(def.label1);
    key.alt = nascom2_ || def.alt1 == nullptr ? text_of(def.alt) : text_of(def.alt1);
    key.width = width;
    key.modifier = modifier;
    key.sticky = sticky;
    if (!key.alt.empty()) {
      key.legends = {{Place::Main, key.label}, {Place::Top, key.alt}};
    }
    return key;
  };
  const auto gap = [](float width) {
    KeyCap key;
    key.width = width;
    return key;
  };
  std::vector<KeyboardRow> rows;
  // The printed rows of the keyboard: numbers and the special keys across the top, then QWERTY,
  // the home row, the shift row, and the CTRL / SPACE / cursor row.
  rows.push_back({});
  for (const char* name : {"Key 1", "Key 2", "Key 3", "Key 4", "Key 5", "Key 6", "Key 7", "Key 8", "Key 9", "Key 0",
                           "Key Minus", "Key At"}) {
    rows.back().keys.push_back(cap(name));
  }
  rows.back().keys.push_back(cap("Key Backspace", 1.5f, true));
  rows.push_back({});
  for (const char* name : {"Key Q", "Key W", "Key E", "Key R", "Key T", "Key Y", "Key U", "Key I", "Key O", "Key P"}) {
    rows.back().keys.push_back(cap(name));
  }
  if (nascom2_) {
    rows.back().keys.push_back(cap("Key Left Bracket"));
    rows.back().keys.push_back(cap("Key Right Bracket"));
  }
  rows.back().keys.push_back(cap("Key Enter", 1.5f, true));
  rows.push_back({});
  for (const char* name : {"Key A", "Key S", "Key D", "Key F", "Key G", "Key H", "Key J", "Key K", "Key L",
                           "Key Semicolon", "Key Colon"}) {
    rows.back().keys.push_back(cap(name));
  }
  rows.push_back({});
  rows.back().keys.push_back(cap("Key Shift", 2.0f, true, true));
  for (const char* name : {"Key Z", "Key X", "Key C", "Key V", "Key B", "Key N", "Key M", "Key Comma", "Key Period",
                           "Key Slash"}) {
    rows.back().keys.push_back(cap(name));
  }
  rows.push_back({});
  if (nascom2_) {
    rows.back().keys.push_back(cap("Key Ctrl", 1.5f, true, true));
  } else {
    rows.back().keys.push_back(gap(1.5f));
  }
  rows.back().keys.push_back(cap("Key Space", 5.0f));
  for (const char* name : {"Key Left", "Key Up", "Key Down", "Key Right"}) {
    rows.back().keys.push_back(cap(name));
  }
  return rows;
}

std::map<std::string, std::string> Keyboard::bindings() {
  std::map<std::string, std::string> map{
      {"Key Backspace", "Backspace"},
      {"Key Enter", "Return, Keypad Enter"},
      {"Key Space", "Space"},
      {"Key Shift", "Left Shift, Right Shift"},
      {"Key Ctrl", "Left Ctrl, Right Ctrl"},
      {"Key Minus", "-"},
      {"Key At", "`"},
      {"Key Semicolon", ";"},
      {"Key Colon", "'"},
      {"Key Comma", ","},
      {"Key Period", "."},
      {"Key Slash", "/"},
      {"Key Left Bracket", "["},
      {"Key Right Bracket", "]"},
      {"Key Up", "Up"},
      {"Key Down", "Down"},
      {"Key Left", "Left"},
      {"Key Right", "Right"},
  };
  for (char c = '0'; c <= '9'; ++c) {
    map[std::string("Key ") + c] = std::string(1, c);
  }
  for (char c = 'A'; c <= 'Z'; ++c) {
    map[std::string("Key ") + c] = std::string(1, c);
  }
  return map;
}

} // namespace vitrine::cores::nascom
