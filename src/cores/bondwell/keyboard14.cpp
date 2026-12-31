// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/bondwell/bw12.cpp and src/devices/machine/kb3600.cpp (BSD-3-Clause, copyright-holders
// Curt Coder)

#include "cores/bondwell/keyboard14.h"

#include <span>

namespace vitrine::cores::bondwell {

namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

} // namespace

// The matrix is the machine's; where the keys that aren't letters or figures stand is a guess.
const std::vector<MatrixRow>& Keyboard14::rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key F1", "F1", "", "", 3, 4, "F1", 1.0f, kModifier},
        {"Key F2", "F2", "", "", 3, 5, "F2", 1.0f, kModifier},
        {"Key F3", "F3", "", "", 3, 6, "F3", 1.0f, kModifier},
        {"Key F4", "F4", "", "", 3, 7, "F4", 1.0f, kModifier},
        {"Key F5", "F5", "", "", 3, 8, "F5", 1.0f, kModifier},
        {"Key F6", "F6", "", "", 3, 9, "F6", 1.0f, kModifier},
        {"Key F7", "F7", "", "", 3, 0, "F7", 1.0f, kModifier},
        {"Key F8", "F8", "", "", 3, 1, "F8", 1.0f, kModifier},
        {"Key F9", "F9", "", "", 3, 2, "F9", 1.0f, kModifier},
        {"Key F10", "F10", "", "", 3, 3, "F10", 1.0f, kModifier},
        {"Key F11", "F11", "", "", 2, 6, "F11", 1.0f, kModifier},
        {"Key F12", "F12", "", "", 2, 7, "F12", 1.0f, kModifier},
        {"Key F13", "F13", "", "", 2, 8, "Left Alt+3", 1.0f, kModifier},
        {"Key F14", "F14", "", "", 2, 9, "Left Alt+4", 1.0f, kModifier},
        {"Key F15", "F15", "", "", 2, 0, "Left Alt+5", 1.0f, kModifier},
        {"Key F16", "F16", "", "", 2, 1, "Left Alt+6", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 2.5f}}},
      {{{"Key Esc", "ESC", "", "", 8, 4, "Escape", 1.0f, kModifier},
        {"Key 1", "1", "!", "", 0, 4, "1"},
        {"Key 2", "2", "\"", "", 0, 5, "2"},
        {"Key 3", "3", "#", "", 0, 6, "3"},
        {"Key 4", "4", "$", "", 0, 7, "4"},
        {"Key 5", "5", "%", "", 0, 8, "5"},
        {"Key 6", "6", "&", "", 0, 9, "6"},
        {"Key 7", "7", "'", "", 0, 0, "7"},
        {"Key 8", "8", "(", "", 0, 1, "8"},
        {"Key 9", "9", ")", "", 0, 2, "9"},
        {"Key 0", "0", "|", "", 0, 3, "0"},
        {"Key -", "-", "=", "", 4, 6, "-"},
        {"Key ^", "^", "~", "", 5, 6, "="},
        {"Key BS", "BS", "", "", 4, 3, "Backspace", 1.5f, kModifier},
        {"Key KP7", "7", "", "", 5, 8, "Keypad 7"},
        {"Key KP8", "8", "", "", 5, 9, "Keypad 8"},
        {"Key KP9", "9", "", "", 5, 0, "Keypad 9"},
        {"Key KP-", "-", "_", "", 8, 1, "Keypad -"}}},
      {{{"Key Tab", "TAB", "", "", 5, 5, "Tab", 1.5f, kModifier},
        {"Key Q", "Q", "", "", 1, 4, "Q"},
        {"Key W", "W", "", "", 1, 5, "W"},
        {"Key E", "E", "", "", 1, 6, "E"},
        {"Key R", "R", "", "", 1, 7, "R"},
        {"Key T", "T", "", "", 1, 8, "T"},
        {"Key Y", "Y", "", "", 1, 9, "Y"},
        {"Key U", "U", "", "", 1, 0, "U"},
        {"Key I", "I", "", "", 1, 1, "I"},
        {"Key O", "O", "", "", 1, 2, "O"},
        {"Key P", "P", "", "", 1, 3, "P"},
        {"Key @", "@", "\\", "", 4, 4, "`"},
        {"Key [", "[", "{", "", 5, 7, "["},
        {"Key Del", "DEL", "", "", 5, 4, "Delete", 1.0f, kModifier},
        {"Key KP4", "4", "", "", 8, 8, "Keypad 4"},
        {"Key KP5", "5", "", "", 8, 9, "Keypad 5"},
        {"Key KP6", "6", "", "", 8, 0, "Keypad 6"},
        {"Key Clear", "CL", "", "", 5, 1, "Home", 1.0f, kModifier}}},
      {{{"Key Ctrl", "CTRL", "", "", -1, 0, "Left Ctrl, Right Ctrl", 1.0f, kShift},
        {"Key Caps Lock", "CAPS", "", "", 2, 5, "CapsLock", 0.75f, kModifier},
        {"Key A", "A", "", "", 7, 4, "A"},
        {"Key S", "S", "", "", 7, 5, "S"},
        {"Key D", "D", "", "", 7, 6, "D"},
        {"Key F", "F", "", "", 7, 7, "F"},
        {"Key G", "G", "", "", 7, 8, "G"},
        {"Key H", "H", "", "", 7, 9, "H"},
        {"Key J", "J", "", "", 7, 0, "J"},
        {"Key K", "K", "", "", 7, 1, "K"},
        {"Key L", "L", "", "", 7, 2, "L"},
        {"Key ;", ";", "+", "", 7, 3, ";"},
        {"Key :", ":", "*", "", 8, 6, "'"},
        {"Key ]", "]", "}", "", 4, 7, "]"},
        {"Key KP1", "1", "", "", 8, 2, "Keypad 1"},
        {"Key KP2", "2", "", "", 5, 2, "Keypad 2"},
        {"Key KP3", "3", "", "", 4, 2, "Keypad 3"},
        {"Key KP Return", "RET", "", "", 8, 7, "Keypad Enter", 1.0f, kModifier}}},
      {{{"Key Shift", "SHIFT", "", "", -1, 0, "Left Shift, Right Shift", 2.0f, kShift},
        {"Key Z", "Z", "", "", 6, 4, "Z"},
        {"Key X", "X", "", "", 6, 5, "X"},
        {"Key C", "C", "", "", 6, 6, "C"},
        {"Key V", "V", "", "", 6, 7, "V"},
        {"Key B", "B", "", "", 6, 8, "B"},
        {"Key N", "N", "", "", 6, 9, "N"},
        {"Key M", "M", "", "", 6, 0, "M"},
        {"Key ,", ",", "<", "", 6, 1, ","},
        {"Key .", ".", ">", "", 6, 2, "."},
        {"Key /", "/", "?", "", 6, 3, "/"},
        {"Key Return", "RETURN", "", "", 2, 2, "Return", 1.5f, kModifier},
        {"Key Line Feed", "LF", "", "", 5, 3, "Insert", 1.0f, kModifier},
        {"Key KP0", "0", "", "", 8, 3, "Keypad 0", 2.0f},
        {"Key KP.", ".", "", "", 2, 3, "Keypad ."}},
       0.0f},
      {{{"Key Up", "↑", "", "", 4, 8, "Up", 1.0f, kModifier},
        {"Key Down", "↓", "", "", 4, 9, "Down", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 1.0f},
        {"Key Space", " ", "", "", 2, 4, "Space", 8.0f},
        {"", "", "", "", -1, 0, "", 1.0f},
        {"Key Left", "←", "", "", 4, 0, "Left", 1.0f, kModifier},
        {"Key Right", "→", "", "", 4, 1, "Right", 1.0f, kModifier}}}};
  return kRows;
}

Keyboard14::Keyboard14(emu::ControllerDefinition& controller)
    : keys_(controller, rows()), shift_(keys_.key_index("Key Shift")), control_(keys_.key_index("Key Ctrl")) {}

void Keyboard14::reset() {
  held_.fill(0);
  code_ = 0;
  sent_ = kBits;
}

bool Keyboard14::sample(const emu::InputFrame& input) {
  constexpr int kContacts = 10;
  keys_.sample(input);
  bool found = false;
  for (std::size_t line = 0; line < held_.size(); ++line) {
    const std::uint32_t down = keys_.line(line);
    held_[line] &= down;
    for (int contact = 0; contact < kContacts && !found; ++contact) {
      const std::uint32_t bit = 1u << contact;
      if ((down & ~held_[line] & bit) == 0) {
        continue;
      }
      held_[line] |= bit;
      const int key = static_cast<int>(line) * kContacts + contact;
      code_ = (key & 0x3F) | (key > 0x3F ? 0x100 : 0) | (keys_.pressed(shift_) ? 0x40 : 0) |
              (keys_.pressed(control_) ? 0x80 : 0);
      sent_ = 0;
      found = true;
    }
  }
  return found;
}

void Keyboard14::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    archive.sync_array("held", std::span(held_));
    archive.sync("code", code_);
    archive.sync("sent", sent_);
  });
}

} // namespace vitrine::cores::bondwell
