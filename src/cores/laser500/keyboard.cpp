// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/vtech/vtech2.cpp (GPL-2.0-or-later, copyright-holder Juergen Buchmueller)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later.

// The matrix is MAME's, checked with the ROM; the rows are a photograph's of a Laser 700.

#include "cores/laser500/keyboard.h"

namespace vitrine::cores::laser500 {
namespace {

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;
constexpr auto kShift = MatrixKey::kShift;

constexpr MatrixKey key(int line, int bit, const char* control, const char* label, const char* shifted,
                        const char* host, float width = 1.0f, std::uint8_t look = kPlain) {
  return {control, label, shifted, "", line, bit, host, width, look};
}

MatrixKey gap(float width) {
  MatrixKey space;
  space.width = width;
  return space;
}

std::vector<MatrixKey> digits() {
  return {key(3, 5, "Key 1", "1", "!", "1"), key(3, 4, "Key 2", "2", "@", "2"), key(3, 3, "Key 3", "3", "#", "3"),
          key(3, 2, "Key 4", "4", "$", "4"), key(3, 1, "Key 5", "5", "%", "5"), key(3, 0, "Key 6", "6", "^", "6"),
          key(4, 0, "Key 7", "7", "&", "7"), key(4, 1, "Key 8", "8", "*", "8"), key(4, 2, "Key 9", "9", "(", "9"),
          key(4, 3, "Key 0", "0", ")", "0"), key(4, 4, "Key -", "-", "_", "-"), key(4, 5, "Key =", "=", "+", "=")};
}

std::vector<MatrixKey> top_letters() {
  return {key(2, 5, "Key Q", "Q", "", "Q"), key(2, 4, "Key W", "W", "", "W"), key(2, 3, "Key E", "E", "", "E"),
          key(2, 2, "Key R", "R", "", "R"), key(2, 1, "Key T", "T", "", "T"), key(2, 0, "Key Y", "Y", "", "Y"),
          key(5, 0, "Key U", "U", "", "U"), key(5, 1, "Key I", "I", "", "I"), key(5, 2, "Key O", "O", "", "O"),
          key(5, 3, "Key P", "P", "", "P")};
}

std::vector<MatrixKey> middle_letters() {
  return {key(1, 5, "Key A", "A", "", "A"),  key(1, 4, "Key S", "S", "", "S"),  key(1, 3, "Key D", "D", "", "D"),
          key(1, 2, "Key F", "F", "", "F"),  key(1, 1, "Key G", "G", "", "G"),  key(1, 0, "Key H", "H", "", "H"),
          key(6, 0, "Key J", "J", "", "J"),  key(6, 1, "Key K", "K", "", "K"),  key(6, 2, "Key L", "L", "", "L"),
          key(6, 3, "Key ;", ";", ":", ";"), key(6, 4, "Key '", "'", "\"", "'")};
}

std::vector<MatrixKey> bottom_letters() {
  return {key(0, 5, "Key Z", "Z", "", "Z"), key(0, 4, "Key X", "X", "", "X"),  key(0, 3, "Key C", "C", "", "C"),
          key(0, 2, "Key V", "V", "", "V"), key(0, 1, "Key B", "B", "", "B"),  key(0, 0, "Key N", "N", "", "N"),
          key(7, 0, "Key M", "M", "", "M"), key(7, 1, "Key ,", ",", "<", ","), key(7, 2, "Key .", ".", ">", "."),
          key(7, 3, "Key /", "/", "?", "/")};
}

void append(std::vector<MatrixKey>& row, std::vector<MatrixKey> keys) {
  row.insert(row.end(), keys.begin(), keys.end());
}

constexpr MatrixKey kShiftLeft = key(0, 6, "Key Shift", "SHIFT", "", "Left Shift, Right Shift", 2.25f, kShift);
constexpr MatrixKey kShiftRight = key(0, 6, "Key Shift", "SHIFT", "", "Left Shift, Right Shift", 1.75f, kShift);
constexpr MatrixKey kControl = key(1, 6, "Key Ctrl", "CTRL", "", "Left Ctrl, Right Ctrl", 1.75f, kShift);
constexpr MatrixKey kReturn = key(6, 6, "Key Return", "RETURN", "", "Return", 2.0f, kModifier);
constexpr MatrixKey kSpace = key(7, 4, "Key Space", "", "", "Space", 8.0f, kPlain);
constexpr MatrixKey kGrave = key(7, 5, "Key `", "`", "~", "`");

std::vector<MatrixRow> rows_350() {
  std::vector<MatrixRow> rows(5);
  append(rows[0].keys, digits());
  rows[1].indent = 0.5f;
  append(rows[1].keys, top_letters());
  rows[1].keys.push_back(kReturn);
  append(rows[2].keys, {kControl});
  append(rows[2].keys, middle_letters());
  append(rows[3].keys, {kShiftLeft});
  append(rows[3].keys, bottom_letters());
  rows[3].keys.push_back(kGrave);
  rows[4].indent = 3.0f;
  rows[4].keys.push_back(kSpace);
  return rows;
}

std::vector<MatrixRow> rows_500() {
  std::vector<MatrixRow> rows(6);
  rows[0].indent = 1.5f;
  append(rows[0].keys, {key(8, 5, "Key F1", "F1", "", "Keypad 1", 1.2f, kAccent),
                        key(8, 4, "Key F2", "F2", "", "Keypad 2", 1.2f, kAccent),
                        key(8, 3, "Key F3", "F3", "", "Keypad 3", 1.2f, kAccent),
                        key(8, 2, "Key F4", "F4", "", "Keypad 4", 1.2f, kAccent),
                        key(9, 0, "Key F5", "F5", "", "Keypad 5", 1.2f, kAccent),
                        key(9, 1, "Key F6", "F6", "", "Keypad 6", 1.2f, kAccent),
                        key(9, 2, "Key F7", "F7", "", "Keypad 7", 1.2f, kAccent),
                        key(9, 3, "Key F8", "F8", "", "Keypad 8", 1.2f, kAccent),
                        key(9, 4, "Key F9", "F9", "", "Keypad 9", 1.2f, kAccent),
                        key(9, 5, "Key F10", "F10", "", "Keypad 0", 1.2f, kAccent)});

  rows[1].keys.push_back(key(3, 6, "Key Esc", "ESC", "", "Tab", 1.0f, kModifier));
  append(rows[1].keys, digits());
  append(rows[1].keys,
         {key(11, 5, "Key \\", "\\", "|", "\\"), key(5, 6, "Key BS", "BS", "", "Backspace", 1.0f, kModifier), gap(0.4f),
          key(11, 0, "Key Ins", "INS", "", "Insert", 1.5f, kModifier),
          key(11, 1, "Key Del", "DEL", "", "Delete", 1.5f, kModifier)});

  rows[2].keys.push_back(key(2, 6, "Key Tab", "TAB", "", "Right Alt", 1.5f, kModifier));
  append(rows[2].keys, top_letters());
  append(rows[2].keys, {key(11, 3, "Key [", "[", "{", "["), key(11, 4, "Key ]", "]", "}", "]"), kReturn,
                        key(10, 5, "Key Del Line", "DEL LINE", "", "Page Down", 1.5f, kModifier),
                        key(10, 4, "Key Home", "HOME", "CLS", "Home", 1.5f, kModifier)});

  append(rows[3].keys, {kControl});
  append(rows[3].keys, middle_letters());
  append(rows[3].keys, {kGrave, key(7, 6, "Key Graph", "GRAPH", "", "Left Alt", 1.6f, kModifier), gap(1.15f),
                        key(10, 3, "Key Up", "↑", "", "Up", 1.0f, kModifier)});

  append(rows[4].keys, {kShiftLeft});
  append(rows[4].keys, bottom_letters());
  append(rows[4].keys, {key(11, 2, "Key Pound", "£", "", "Page Up"), kShiftRight, gap(0.35f),
                        key(10, 2, "Key Left", "←", "", "Left", 1.5f, kModifier),
                        key(10, 1, "Key Right", "→", "", "Right", 1.5f, kModifier)});

  append(rows[5].keys, {key(-1, 0, "Key Reset", "RESET", "", "End", 1.5f, kModifier), gap(0.5f),
                        key(10, 6, "Key Caps Lock", "CAP LOCK", "", "CapsLock", 1.5f, kModifier), kSpace, gap(4.8f),
                        key(10, 0, "Key Down", "↓", "", "Down", 1.0f, kModifier)});
  return rows;
}

} // namespace

std::vector<MatrixRow> keyboard_rows(bool laser350) { return laser350 ? rows_350() : rows_500(); }

std::uint8_t language_contacts(const std::string& language) {
  if (language == "french") {
    return 0x20;
  }
  return language == "german" ? 0x10 : 0x00;
}

std::size_t font_page(const std::string& language) {
  if (language == "french") {
    return 0x1800;
  }
  return language == "german" ? 0x1000 : 0;
}

} // namespace vitrine::cores::laser500
