// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/controller.h"
#include "emu/services.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::sc3000 {

// Which legends the keys carry: the Japanese SK-1100 keyboard, or the export keyboard (the French Yeno and the
// Australian and New Zealand machines, whose keys carry Latin diacritics instead of kana).
enum class Layout { Japanese, Export };

// The SK-1100 keyboard, built into the SC-3000: an 8 x 8 matrix of seven rows on each of the PPI's ports A and B
// (active low). Port C's low three bits pick the row; row 7 disables the keyboard and lets the joysticks be read.
// The definitions are MAME's sk1100.cpp input ports (BSD-3-Clause, Curt Coder), in the machine's physical rows
// for the on-screen keyboard.
struct KeyDefinition {
  const char* control;  // the controller button ("Key 1")
  std::uint8_t row;     // the PPI port C latch, 0-6
  std::uint8_t bit;     // the bit in port A or port B
  bool port_b;
  const char* main;     // the key's main legend
  const char* shifted;  // the legend above it (shifted or alternate mode), or ""
  const char* keyword;  // the BASIC keyword printed below it, or ""
};

inline constexpr int kKeyCount = 62;

inline constexpr std::array<KeyDefinition, kKeyCount> kKeys = {{
    // Physical row 1: digits and the symbols to their right.
    {"Key 1", 0, 0, false, "1", "!", "GOTO"},
    {"Key 2", 1, 0, false, "2", "\"", "GOSUB"},
    {"Key 3", 2, 0, false, "3", "#", "RETURN"},
    {"Key 4", 3, 0, false, "4", "$", "SCREEN"},
    {"Key 5", 4, 0, false, "5", "%", "POSITION"},
    {"Key 6", 5, 0, false, "6", "&", "COLOR"},
    {"Key 7", 6, 0, false, "7", "'", "LINE"},
    {"Key 8", 0, 0, true, "8", "(", "PSET"},
    {"Key 9", 1, 0, true, "9", ")", "SAVE\""},
    {"Key 0", 2, 0, true, "0", "", "LOAD\""},
    {"Key Minus", 3, 0, true, "-", "=", "VERIFY\""},
    {"Key Caret", 4, 0, true, "^", "~", "AUTO"},
    {"Key Yen", 5, 0, true, "¥", "|", "RUN"},
    // Physical row 2: QWERTYUIOP and the two keys after P.
    {"Key Q", 0, 1, false, "Q", "", "REM"},
    {"Key W", 1, 1, false, "W", "", "DATA"},
    {"Key E", 2, 1, false, "E", "", "READ"},
    {"Key R", 3, 1, false, "R", "", "RESTORE"},
    {"Key T", 4, 1, false, "T", "", "INPUT"},
    {"Key Y", 5, 1, false, "Y", "", "DIM"},
    {"Key U", 6, 1, false, "U", "", "FOR"},
    {"Key I", 0, 7, false, "I", "", "TO"},
    {"Key O", 1, 7, false, "O", "", "STEP"},
    {"Key P", 2, 7, false, "P", "", "NEXT"},
    {"Key At", 3, 7, false, "@", "`", "IF"},
    {"Key Left Bracket", 4, 7, false, "[", "{", "THEN"},
    // Physical row 3: ASDFGHJKL and ; : ].
    {"Key A", 0, 2, false, "A", "", "CHR$("},
    {"Key S", 1, 2, false, "S", "", "STR$("},
    {"Key D", 2, 2, false, "D", "", "TIME$"},
    {"Key F", 3, 2, false, "F", "", "LEFT$("},
    {"Key G", 4, 2, false, "G", "", "RIGHT$("},
    {"Key H", 5, 2, false, "H", "", "MID$("},
    {"Key J", 6, 2, false, "J", "", "SIN("},
    {"Key K", 0, 6, false, "K", "", "COS("},
    {"Key L", 1, 6, false, "L", "", "TAN("},
    {"Key Semicolon", 2, 6, false, ";", "+", "RAD("},
    {"Key Colon", 3, 6, false, ":", "*", "PRINT"},
    {"Key Right Bracket", 4, 6, false, "]", "}", "LIST"},
    // Physical row 4: Shift, ZXCVBNM and , . / π.
    {"Key Shift", 6, 3, true, "SHIFT", "", ""},
    {"Key Z", 0, 3, false, "Z", "", "ASC("},
    {"Key X", 1, 3, false, "X", "", "VAL("},
    {"Key C", 2, 3, false, "C", "", "SQR("},
    {"Key V", 3, 3, false, "V", "", "EXP("},
    {"Key B", 4, 3, false, "B", "", "LOG("},
    {"Key N", 5, 3, false, "N", "", "ABS("},
    {"Key M", 6, 3, false, "M", "", "INT("},
    {"Key Comma", 0, 5, false, ",", "<", "SGN("},
    {"Key Period", 1, 5, false, ".", ">", "RND("},
    {"Key Slash", 2, 5, false, "/", "?", "FRE"},
    {"Key Backslash", 3, 5, false, "π", "\\", "PI"},
    // Physical row 5: the controls, space, the editing keys and the cursor diamond.
    {"Key Func", 5, 3, true, "FUNC", "", ""},
    {"Key Kana", 0, 4, false, "KANA", "", ""},
    {"Key Graph", 6, 1, true, "GRAPH", "", ""},
    {"Key Ctrl", 6, 2, true, "CTRL", "", ""},
    {"Key Space", 1, 4, false, "SPACE", "", ""},
    {"Key Clr Home", 2, 4, false, "CLR", "HOME", "CLS"},
    {"Key Del Ins", 3, 4, false, "DEL", "INS", "DELETE"},
    {"Key Left", 5, 5, false, "←", "", ""},
    {"Key Down", 4, 5, false, "↓", "", ""},
    {"Key Up", 6, 6, false, "↑", "", ""},
    {"Key Right", 6, 5, false, "→", "", ""},
    {"Key Return", 5, 6, false, "RETURN", "", ""},
    {"Key Break", 6, 0, true, "BREAK", "", ""},
}};

// The keyboard's buttons in the controller definition. `layout` picks the legends shown (the keys pressed are the
// same on both keyboards).
class Keyboard {
public:
  Keyboard(emu::ControllerDefinition& controller, Layout layout);

  void sample(const emu::InputFrame& input);
  [[nodiscard]] std::uint8_t port_a(int row) const;
  [[nodiscard]] std::uint8_t port_b(int row) const;

  [[nodiscard]] static std::vector<emu::KeyboardRow> rows(Layout layout);
  [[nodiscard]] static std::map<std::string, std::string> default_bindings();

private:
  Layout layout_;
  std::array<int, kKeyCount> buttons_{};
  std::array<std::uint8_t, 8> port_a_{};
  std::array<std::uint8_t, 8> port_b_{};
};

} // namespace vitrine::cores::sc3000
