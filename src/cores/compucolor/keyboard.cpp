// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The contacts and the keys' legends follow MAME's src/mame/isc/compucolor.cpp (BSD-3-Clause, Curt Coder).

#include "cores/compucolor/keyboard.h"

namespace vitrine::cores::compucolor {
namespace {

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;
constexpr auto kShift = MatrixKey::kShift;

constexpr std::size_t kModifierLine = 16;
constexpr std::uint8_t kModifierBits = 0x70; // control, shift and repeat
constexpr std::uint8_t kCapsLockBit = 0x80;

MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width, kPlain}; }

// The third legend is what the key does after ESC, or what a function key draws after PLOT.
std::vector<MatrixRow> rows() {
  return {
      {{{"Key F0", "F0", "", "VECT INC", 15, 3, "F10", 1.00f, kAccent},
        {"Key F1", "F1", "", "VECT Y1", 14, 3, "F1", 1.00f, kAccent},
        {"Key F2", "F2", "", "VECT X1", 13, 3, "F2", 1.00f, kAccent},
        {"Key F3", "F3", "", "Y BAR INC", 12, 3, "F3", 1.00f, kAccent},
        {"Key F4", "F4", "", "Y BAR YM", 11, 3, "F4", 1.00f, kAccent},
        {"Key F5", "F5", "", "Y BAR X", 10, 3, "F5", 1.00f, kAccent},
        {"Key F6", "F6", "", "Y BAR YO", 9, 3, "F6", 1.00f, kAccent},
        {"Key F7", "F7", "", "X BAR INC", 8, 3, "F7", 1.00f, kAccent},
        {"Key F8", "F8", "", "X BAR XM", 7, 3, "F8", 1.00f, kAccent},
        {"Key F9", "F9", "", "X BAR Y", 6, 3, "F9", 1.00f, kAccent},
        {"Key F10", "F10", "", "X BAR XO", 5, 3, "Right Alt+0", 1.00f, kAccent},
        {"Key F11", "F11", "", "POINT INC", 4, 3, "F11", 1.00f, kAccent},
        {"Key F12", "F12", "", "POINT Y", 3, 3, "F12", 1.00f, kAccent},
        {"Key F13", "F13", "", "POINT X", 2, 3, "Right Alt+3", 1.00f, kAccent},
        {"Key F14", "F14", "", "CHAR", 1, 3, "Right Alt+4", 1.00f, kAccent},
        {"Key F15", "F15", "", "PLOT ESC", 0, 3, "Right Alt+5", 1.00f, kAccent},
        gap(0.25f),
        {"Key CPU Reset", "CPU RESET", "", "", -1, 0, "", 1.50f, kModifier},
        {"Key Break", "BREAK ATTN", "", "", 15, 4, "End", 1.50f, kModifier}}},
      {{{"Key Auto", "AUTO", "", "", 10, 4, "PageDown", 1.25f, kModifier},
        {"Key 1", "1", "!", "", 14, 0, "1"},
        {"Key 2", "2", "\"", "", 13, 0, "2"},
        {"Key 3", "3", "#", "", 12, 0, "3"},
        {"Key 4", "4", "$", "", 11, 0, "4"},
        {"Key 5", "5", "%", "", 10, 0, "5"},
        {"Key 6", "6", "&", "", 9, 0, "6"},
        {"Key 7", "7", "'", "", 8, 0, "7"},
        {"Key 8", "8", "(", "", 7, 0, "8"},
        {"Key 9", "9", ")", "", 6, 0, "9"},
        {"Key 0", "0", "", "", 15, 0, "0"},
        {"Key -", "-", "=", "", 2, 0, "-"},
        {"Key ^", "^", "", "USER", 1, 2, "="},
        {"Key \\", "\\", "", "45 UP", 3, 2, "\\"},
        {"Key _", "_", "", "CRT", 0, 2, "`"},
        gap(0.25f),
        {"Key Insert Char", "INSERT CHAR", "", "", 14, 4, "Right Alt+I", 1.00f, kModifier},
        {"Key Delete Char", "DELETE CHAR", "", "", 11, 4, "Right Alt+D", 1.00f, kModifier},
        {"Key Home", "HOME", "", "", 7, 4, "Home", 1.00f, kModifier},
        {"Key Up", "UP", "", "", 3, 5, "Up", 1.00f, kModifier}}},
      {{{"Key Tab", "TAB", "", "", 6, 4, "Tab", 1.50f, kModifier},
        {"Key Q", "Q", "", "INS CHAR", 14, 2, "Q"},
        {"Key W", "W", "", "BASIC", 8, 2, "W"},
        {"Key E", "E", "", "BSC RST", 10, 1, "E"},
        {"Key R", "R", "", "BAUD RATE", 13, 2, "R"},
        {"Key T", "T", "", "TEXT EDIT", 11, 2, "T"},
        {"Key Y", "Y", "", "TEST", 6, 2, "Y"},
        {"Key U", "U", "", "INS LINE", 10, 2, "U"},
        {"Key I", "I", "", "", 6, 1, "I"},
        {"Key O", "O", "", "", 0, 1, "O"},
        {"Key P", "P", "", "CPU OP", 15, 2, "P"},
        {"Key @", "@", "", "NULL", 15, 1, "["},
        {"Key [", "[", "", "VIS", 4, 2, "Left Alt"},
        {"Key ]", "]", "", "BLCK", 2, 2, "]"},
        {"Key Esc", "ESC", "", "", 4, 5, "Insert", 1.00f, kModifier},
        gap(0.50f),
        {"Key Insert Line", "INSERT LINE", "", "", 12, 4, "Right Alt+Insert", 1.00f, kModifier},
        {"Key Delete Line", "DELETE LINE", "", "", 13, 4, "Right Alt+Delete", 1.00f, kModifier},
        {"Key Erase Line", "ERASE LINE", "", "", 4, 4, "Right Alt+End", 1.00f, kModifier},
        {"Key Down", "DOWN", "", "", 5, 4, "Down", 1.00f, kModifier}}},
      {{{"Key Control", "CONTROL", "", "", 16, 4, "Left Ctrl, Right Ctrl", 1.00f, kShift},
        {"Key Caps Lock", "CAPS LOCK", "", "", -1, 0, "CapsLock", 1.00f, kModifier},
        {"Key A", "A", "", "PROT BLND", 14, 1, "A"},
        {"Key S", "S", "", "ASMB", 12, 2, "S"},
        {"Key D", "D", "", "DISK FCS", 11, 1, "D"},
        {"Key F", "F", "", "", 9, 1, "F"},
        {"Key G", "G", "", "BELL", 8, 1, "G"},
        {"Key H", "H", "", "HALF", 7, 1, "H"},
        {"Key J", "J", "", "", 5, 1, "J"},
        {"Key K", "K", "", "ROLL", 4, 1, "K"},
        {"Key L", "L", "", "LOCL", 3, 1, "L"},
        {"Key ;", ";", "+", "", 4, 0, ";"},
        {"Key :", ":", "*", "", 5, 0, "'"},
        {"Key Return", "RETURN", "", "", 2, 4, "Return", 2.00f, kModifier},
        gap(0.50f),
        {"Key Erase Page", "ERASE PAGE", "", "", 3, 4, "Delete", 1.00f, kModifier},
        {"Key List", "LIST", "", "", 8, 4, "Right Alt+L", 1.00f, kModifier},
        {"Key Left", "LEFT", "", "", 5, 5, "Left, Backspace", 1.00f, kModifier},
        {"Key Right", "RIGHT", "", "", 6, 5, "Right", 1.00f, kModifier}}},
      {{{"Key Shift", "SHIFT", "", "", 16, 5, "Left Shift, Right Shift", 2.00f, kShift},
        {"Key Z", "Z", "", "45 DW", 5, 2, "Z"},
        {"Key X", "X", "", "XMIT", 7, 2, "X"},
        {"Key C", "C", "", "CURSOR", 12, 1, "C"},
        {"Key V", "V", "", "DEL LINE", 9, 2, "V"},
        {"Key B", "B", "", "PLOT", 13, 1, "B"},
        {"Key N", "N", "", "", 1, 1, "N"},
        {"Key M", "M", "", "TERM", 2, 1, "M"},
        {"Key ,", ",", "<", "", 3, 0, ","},
        {"Key .", ".", ">", "", 1, 0, "."},
        {"Key /", "/", "?", "", 0, 0, "/"},
        {"Key Shift", "SHIFT", "", "", 16, 5, "", 2.00f, kShift},
        {"Key Repeat", "REPEAT", "", "", 16, 6, "PageUp", 1.00f, kModifier},
        gap(1.50f),
        {"Key FG On", "FG ON", "", "", 2, 5, "Right Alt+F", 1.00f, kModifier},
        {"Key BG On", "BG ON", "", "", 1, 5, "Right Alt+B", 1.00f, kModifier},
        {"Key Blink On", "BLINK ON", "", "", 0, 5, "Right Alt+K", 1.00f, kModifier}}},
      {{{"Key Poke", "POKE", "", "", 9, 4, "Right Alt+E", 1.00f, kModifier},
        {"Key Print", "PRINT", "", "", 10, 5, "Right Alt+P", 1.00f, kModifier},
        {"Key Load", "LOAD", "", "", 11, 5, "Right Alt+O", 1.00f, kModifier},
        {"Key Space", "", "", "", 15, 6, "Space", 7.00f},
        {"Key Save", "SAVE", "", "", 12, 5, "Right Alt+S", 1.00f, kModifier},
        {"Key Plot", "PLOT", "", "", 13, 5, "Right Alt+T", 1.00f, kModifier},
        {"Key Put", "PUT", "", "", 14, 5, "Right Alt+U", 1.00f, kModifier},
        {"Key Out", "OUT", "", "", 15, 5, "Right Alt+Q", 1.00f, kModifier},
        gap(0.50f),
        {"Key Keypad *", "×", "", "", 5, 6, "Keypad *"},
        {"Key Keypad +", "+", "", "", 4, 6, "Keypad +"},
        {"Key Keypad =", "=", "", "", 2, 6, "Keypad Enter"},
        {"Key A7 On", "A7 ON", "", "", 1, 4, "Right Alt+7", 1.00f, kModifier},
        {"Key A7 Off", "BL/A7 OFF", "", "", 0, 4, "Right Alt+8", 1.00f, kModifier}}},
  };
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller)
    : keys_(controller, rows()), reset_key_(keys_.key_index("Key CPU Reset")),
      caps_key_(keys_.key_index("Key Caps Lock")) {}

void Keyboard::sample(const emu::InputFrame& input) {
  keys_.sample(input);
  const bool caps = keys_.pressed(caps_key_);
  if (caps && !caps_held_) {
    caps_lock_ = !caps_lock_;
  }
  caps_held_ = caps;
}

std::uint8_t Keyboard::modifiers() const {
  const auto open = static_cast<std::uint8_t>(~keys_.line(kModifierLine) & kModifierBits);
  return static_cast<std::uint8_t>(open | (caps_lock_ ? kCapsLockBit : 0));
}

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(rows()); }

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("compucolor_keyboard", 1, [&] {
    archive.sync("caps_lock", caps_lock_);
    archive.sync("caps_held", caps_held_);
  });
}

} // namespace vitrine::cores::compucolor
