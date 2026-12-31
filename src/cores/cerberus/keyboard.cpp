// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// Derived from: breakintoprogram/cerberus @ fe34f7587e43e49838b209596e61c9dc61e3ba0f
//   cat/src/PS2Keyboard/PS2Keyboard.cpp (the codes of the US key map, by Paul Stoffregen, LGPL-2.1-or-later)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors; a PC keyboard as
//   Vitrine's control buttons and on-screen keyboard.

#include "cores/cerberus/keyboard.h"

#include <span>
#include <string_view>
#include <utility>

namespace vitrine::cerberus {
namespace {

// The codes of CAT's PS2Keyboard.h for keys that give no character.
constexpr char kEsc = 27;
constexpr char kTab = 9;
constexpr char kEnter = 13;
constexpr char kDelete = 127;  // the library's PS2_BACKSPACE, PS2_DELETE and so the key the BIOS takes for a rubout
constexpr char kInsert = 2;
constexpr char kUp = 11;
constexpr char kDown = 10;
constexpr char kLeft = 8;
constexpr char kRight = 21;
constexpr char kPageUp = 25;
constexpr char kPageDown = 26;
constexpr char kF12 = 1;

struct Key {
  const char* label; // empty: a gap, or no control
  const char* cap;   // empty: the label
  const char* alt;   // the shifted symbol shown on the key
  const char* host;
  char plain;
  char shifted;
  float width = 1;
  bool modifier = false;
  bool sticky = false;
  bool shift = false; // the keyboard's two Shift keys
};
using Row = std::vector<Key>;

constexpr float kGap = 0.25F;

Key gap(float width) { return {"", "", "", "", 0, 0, width}; }

// The rows as a PC keyboard has them; the codes are the US key map's (PS2Keyboard.cpp) by set-2 scan code.
const std::vector<Row>& rows() {
  static const std::vector<Row> kRows = {
      {{"Esc", "", "", "Escape", kEsc, kEsc, 1, true},
       gap(1),
       {"F1", "", "", "F1", 0, 0, 1, true},
       {"F2", "", "", "F2", 0, 0, 1, true},
       {"F3", "", "", "F3", 0, 0, 1, true},
       {"F4", "", "", "F4", 0, 0, 1, true},
       gap(0.5F),
       {"F5", "", "", "F5", 0, 0, 1, true},
       {"F6", "", "", "F6", 0, 0, 1, true},
       {"F7", "", "", "F7", 0, 0, 1, true},
       {"F8", "", "", "F8", 0, 0, 1, true},
       gap(0.5F),
       {"F9", "", "", "F9", 0, 0, 1, true},
       {"F10", "", "", "F10", 0, 0, 1, true},
       {"F11", "", "", "F11", 0, 0, 1, true},
       {"F12", "", "", "F12", kF12, kF12, 1, true},
       gap(kGap),
       {"Print Screen", "PrtSc", "", "PrintScreen", 0, 0, 1, true},
       {"Scroll Lock", "ScrLk", "", "ScrollLock", 0, 0, 1, true},
       {"Pause", "", "", "Pause", 0, 0, 1, true}},
      {{"`", "", "~", "`", '`', '~'},
       {"1", "", "!", "1", '1', '!'},
       {"2", "", "@", "2", '2', '@'},
       {"3", "", "#", "3", '3', '#'},
       {"4", "", "$", "4", '4', '$'},
       {"5", "", "%", "5", '5', '%'},
       {"6", "", "^", "6", '6', '^'},
       {"7", "", "&", "7", '7', '&'},
       {"8", "", "*", "8", '8', '*'},
       {"9", "", "(", "9", '9', '('},
       {"0", "", ")", "0", '0', ')'},
       {"-", "", "_", "-", '-', '_'},
       {"=", "", "+", "=", '=', '+'},
       {"Backspace", "Back", "", "Backspace", kDelete, kDelete, 2, true},
       gap(kGap),
       {"Insert", "Ins", "", "Insert", kInsert, kInsert, 1, true},
       {"Home", "", "", "Home", 0, 0, 1, true},
       {"Page Up", "PgUp", "", "PageUp", kPageUp, kPageUp, 1, true},
       gap(kGap),
       {"Num Lock", "Num", "", "NumLock", 0, 0, 1, true},
       {"Keypad /", "/", "", "Keypad /", '/', '/', 1},
       {"Keypad *", "*", "", "Keypad *", '*', '*', 1},
       {"Keypad -", "-", "", "Keypad -", '-', '-', 1}},
      {{"Tab", "", "", "Tab", kTab, kTab, 1.5F, true},
       {"Q", "", "", "Q", 'q', 'Q'},
       {"W", "", "", "W", 'w', 'W'},
       {"E", "", "", "E", 'e', 'E'},
       {"R", "", "", "R", 'r', 'R'},
       {"T", "", "", "T", 't', 'T'},
       {"Y", "", "", "Y", 'y', 'Y'},
       {"U", "", "", "U", 'u', 'U'},
       {"I", "", "", "I", 'i', 'I'},
       {"O", "", "", "O", 'o', 'O'},
       {"P", "", "", "P", 'p', 'P'},
       {"[", "", "{", "[", '[', '{'},
       {"]", "", "}", "]", ']', '}'},
       gap(1.5F),
       gap(kGap),
       {"Delete", "Del", "", "Delete", kDelete, kDelete, 1, true},
       {"End", "", "", "End", 0, 0, 1, true},
       {"Page Down", "PgDn", "", "PageDown", kPageDown, kPageDown, 1, true},
       gap(kGap),
       {"Keypad 7", "7", "", "Keypad 7", '7', '7'},
       {"Keypad 8", "8", "", "Keypad 8", '8', '8'},
       {"Keypad 9", "9", "", "Keypad 9", '9', '9'},
       {"Keypad +", "+", "", "Keypad +", '+', '+'}},
      {{"Caps Lock", "Caps", "", "CapsLock", 0, 0, 1.75F, true},
       {"A", "", "", "A", 'a', 'A'},
       {"S", "", "", "S", 's', 'S'},
       {"D", "", "", "D", 'd', 'D'},
       {"F", "", "", "F", 'f', 'F'},
       {"G", "", "", "G", 'g', 'G'},
       {"H", "", "", "H", 'h', 'H'},
       {"J", "", "", "J", 'j', 'J'},
       {"K", "", "", "K", 'k', 'K'},
       {"L", "", "", "L", 'l', 'L'},
       {";", "", ":", ";", ';', ':'},
       {"'", "", "\"", "'", '\'', '"'},
       {"\\", "", "|", "\\", '\\', '|', 1.25F},
       {"Enter", "", "", "Return", kEnter, kEnter, 1.25F, true},
       gap(kGap + 3 + kGap),
       {"Keypad 4", "4", "", "Keypad 4", '4', '4'},
       {"Keypad 5", "5", "", "Keypad 5", '5', '5'},
       {"Keypad 6", "6", "", "Keypad 6", '6', '6'}},
      {{"Left Shift", "Shift", "", "Left Shift", 0, 0, 1.25F, true, true, true},
       {"Z", "", "", "Z", 'z', 'Z'},
       {"X", "", "", "X", 'x', 'X'},
       {"C", "", "", "C", 'c', 'C'},
       {"V", "", "", "V", 'v', 'V'},
       {"B", "", "", "B", 'b', 'B'},
       {"N", "", "", "N", 'n', 'N'},
       {"M", "", "", "M", 'm', 'M'},
       {",", "", "<", ",", ',', '<'},
       {".", "", ">", ".", '.', '>'},
       {"/", "", "?", "/", '/', '?'},
       {"Right Shift", "Shift", "", "Right Shift", 0, 0, 2.75F, true, true, true},
       gap(kGap + 1),
       {"Up", "\xE2\x86\x91", "", "Up", kUp, kUp, 1, true},
       gap(1 + kGap),
       {"Keypad 1", "1", "", "Keypad 1", '1', '1'},
       {"Keypad 2", "2", "", "Keypad 2", '2', '2'},
       {"Keypad 3", "3", "", "Keypad 3", '3', '3'},
       {"Keypad Enter", "Enter", "", "Keypad Enter", kEnter, kEnter, 1, true}},
      {{"Left Ctrl", "Ctrl", "", "Left Ctrl", 0, 0, 1.25F, true, true},
       {"Left GUI", "GUI", "", "Left GUI", 0, 0, 1.25F, true, true},
       {"Left Alt", "Alt", "", "Left Alt", 0, 0, 1.25F, true, true},
       {"Space", " ", "", "Space", ' ', ' ', 6.25F},
       {"Right Alt", "AltGr", "", "Right Alt", 0, 0, 1.25F, true, true},
       {"Right GUI", "GUI", "", "Right GUI", 0, 0, 1.25F, true, true},
       {"Menu", "", "", "Application", 0, 0, 1.25F, true},
       {"Right Ctrl", "Ctrl", "", "Right Ctrl", 0, 0, 1.25F, true, true},
       gap(kGap),
       {"Left", "\xE2\x86\x90", "", "Left", kLeft, kLeft, 1, true},
       {"Down", "\xE2\x86\x93", "", "Down", kDown, kDown, 1, true},
       {"Right", "\xE2\x86\x92", "", "Right", kRight, kRight, 1, true},
       gap(kGap),
       {"Keypad 0", "0", "", "Keypad 0", '0', '0', 2},
       {"Keypad .", ".", "", "Keypad .", '.', '.', 1}},
  };
  return kRows;
}

} // namespace

Keys::Keys(emu::ControllerDefinition& controller) {
  for (const Row& row : rows()) {
    for (const Key& key : row) {
      if (key.label[0] == '\0') {
        continue; // a gap
      }
      const std::size_t control = controller.add_button(std::string("Key ") + key.label, "Keyboard");
      buttons_.push_back({control, static_cast<std::uint8_t>(key.plain), static_cast<std::uint8_t>(key.shifted),
                          key.shift});
    }
  }
  held_.resize(buttons_.size());
}

void Keys::release_all() {
  held_.assign(held_.size(), 0);
  shifts_ = 0;
}

std::size_t Keys::update(const emu::InputFrame& input, std::array<std::uint8_t, 16>& out) {
  std::size_t count = 0;
  // The Shift keys first, so that a shift and a key pressed in the same frame give the shifted character.
  for (const bool shifts : {true, false}) {
    for (std::size_t index = 0; index < buttons_.size(); ++index) {
      const Button& button = buttons_[index];
      if (button.shift != shifts) {
        continue;
      }
      const std::uint8_t down = input.pressed(button.control) ? 1 : 0;
      if (down == held_[index]) {
        continue;
      }
      held_[index] = down;
      if (button.shift) {
        shifts_ += down != 0 ? 1 : -1;
        continue;
      }
      if (down == 0) {
        continue;
      }
      const std::uint8_t code = shifts_ > 0 ? button.shifted : button.plain;
      if (code != 0 && count < out.size()) {
        out[count++] = code;
      }
    }
  }
  return count;
}

std::vector<emu::KeyboardRow> Keys::keyboard_layout() const {
  std::vector<emu::KeyboardRow> layout;
  for (const Row& row : rows()) {
    emu::KeyboardRow& out = layout.emplace_back();
    for (const Key& key : row) {
      emu::KeyCap cap;
      cap.width = key.width;
      if (key.label[0] != '\0') {
        const std::string_view text = key.cap;
        cap.control = "Key " + std::string(key.label);
        cap.label = text.empty() ? std::string_view(key.label) : text == " " ? std::string_view{} : text;
        cap.alt = key.alt;
        cap.sticky = key.sticky;
        cap.modifier = key.modifier;
      }
      out.keys.push_back(std::move(cap));
    }
  }
  return layout;
}

std::map<std::string, std::string> Keys::bindings() {
  std::map<std::string, std::string> result;
  for (const Row& row : rows()) {
    for (const Key& key : row) {
      if (key.label[0] != '\0' && key.host[0] != '\0') {
        result[std::string("Key ") + key.label] = key.host;
      }
    }
  }
  return result;
}

void Keys::sync_state(emu::StateArchive& archive) {
  archive.section("Keys", 1, [&] {
    archive.sync_array("held", std::span(held_));
    archive.sync("shifts", shifts_);
  });
}

} // namespace vitrine::cerberus
