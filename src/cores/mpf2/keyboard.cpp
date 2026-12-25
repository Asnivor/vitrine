// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The contacts are those of the table in Microdigital's technical manual (figure IV.1), which MAME's driver
// (src/mame/apple/tk2000.cpp, BSD-3-Clause) has as well. The rows and legends are those of the MPF-II's own manual
// (figure 2-3) and of a photograph of a TK2000. The word that each key writes with CONTROL and B is the ROM's.

#include "cores/mpf2/keyboard.h"

namespace vitrine::cores::mpf2 {
namespace {

constexpr auto kAccent = MatrixKey::kAccent;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;
constexpr float kFiveKeys = 5.0f;

constexpr MatrixKey kDigits[] = {{"Key 1", "1", "!", "", 3, 5, "1"}, {"Key 2", "2", "\"", "", 3, 4, "2"},
                                 {"Key 3", "3", "#", "", 3, 3, "3"}, {"Key 4", "4", "$", "", 3, 2, "4"},
                                 {"Key 5", "5", "%", "", 3, 1, "5"}, {"Key 6", "6", "&", "", 4, 1, "6"},
                                 {"Key 7", "7", "'", "", 4, 2, "7"}, {"Key 8", "8", "(", "", 4, 3, "8"},
                                 {"Key 9", "9", ")", "", 4, 4, "9"}, {"Key 0", "0", "*", "", 4, 5, "0"}};
constexpr MatrixKey kUpper[] = {{"Key Q", "Q", "", "", 2, 5, "Q"},  {"Key W", "W", "", "", 2, 4, "W"},
                                {"Key E", "E", "", "", 2, 3, "E"},  {"Key R", "R", "", "", 2, 2, "R"},
                                {"Key T", "T", "", "", 2, 1, "T"},  {"Key Y", "Y", "", "", 5, 1, "Y"},
                                {"Key U", "U", "", "", 5, 2, "U"},  {"Key I", "I", "-", "", 5, 3, "I"},
                                {"Key O", "O", "=", "", 5, 4, "O"}, {"Key P", "P", "+", "", 5, 5, "P"}};
constexpr MatrixKey kMiddle[] = {{"Key A", "A", "", "", 1, 5, "A"},  {"Key S", "S", "", "", 1, 4, "S"},
                                 {"Key D", "D", "", "", 1, 3, "D"},  {"Key F", "F", "", "", 1, 2, "F"},
                                 {"Key G", "G", "", "", 1, 1, "G"},  {"Key H", "H", "", "", 6, 1, "H"},
                                 {"Key J", "J", "", "", 6, 2, "J"},  {"Key K", "K", "^", "", 6, 3, "K"},
                                 {"Key L", "L", "@", "", 6, 4, "L"}, {"Key :", ":", ";", "", 6, 5, ";"}};
constexpr MatrixKey kLower[] = {{"Key Z", "Z", "", "", 0, 5, "Z"},  {"Key X", "X", "", "", 0, 4, "X"},
                                {"Key C", "C", "", "", 0, 3, "C"},  {"Key V", "V", "", "", 0, 2, "V"},
                                {"Key B", "B", "", "", 0, 1, "B"},  {"Key N", "N", "", "", 7, 1, "N"},
                                {"Key M", "M", "", "", 7, 2, "M"},  {"Key ,", ",", "<", "", 7, 3, ","},
                                {"Key .", ".", ">", "", 7, 4, "."}, {"Key ?", "?", "/", "", 7, 5, "/"}};

constexpr MatrixKey kLeft = {"Key Left", "←", "", "", 3, 0, "Left, Backspace", 1.0f, kAccent};
constexpr MatrixKey kRight = {"Key Right", "→", "", "", 4, 0, "Right", 1.0f, kAccent};
constexpr MatrixKey kDown = {"Key Down", "↓", "", "", 5, 0, "Down", 1.0f, kAccent};
constexpr MatrixKey kUp = {"Key Up", "↑", "", "", 6, 0, "Up", 1.0f, kAccent};

MatrixKey space(float width) { return {"Key Space", "", "", "", 2, 0, "Space", width}; }
MatrixKey shift(float width) { return {"Key Shift", "SHIFT", "", "", 0, 0, "Left Shift, Right Shift", width, kShift}; }
MatrixKey control(float width) {
  return {"Key Control", "CONTROL", "", "", kControlLine, 0, "Left Ctrl, Right Ctrl", width, kShift};
}
MatrixKey enter(const char* label, float width) {
  return {"Key Return", label, "", "", 7, 0, "Return", width, kModifier};
}
MatrixKey fire(float width) { return {"Key Fire", "FIRE", "", "", kFireLine, kFireBit, "Tab", width, kModifier}; }

template <std::size_t kCount>
void append(MatrixRow& row, const MatrixKey (&keys)[kCount]) {
  row.keys.insert(row.keys.end(), std::begin(keys), std::end(keys));
}

// The MPF-II's 49 keys: RESET, which the machine adds, ends the first row.
std::vector<MatrixRow> multitech() {
  std::vector<MatrixRow> rows(5);
  append(rows[0], kDigits);
  rows[1].indent = 0.4f;
  append(rows[1], kUpper);
  rows[2].indent = 0.6f;
  append(rows[2], kMiddle);
  rows[3].indent = 0.9f;
  append(rows[3], kLower);
  rows[4].keys = {shift(1.6f), control(1.6f), space(1.5f), kLeft, kRight, kDown, kUp, enter("←┘", 1.8f)};
  return rows;
}

// The TK2000's, between two RESETs. Its REPEAT key isn't in the matrix, and the manual doesn't mention it.
std::vector<MatrixRow> microdigital() {
  std::vector<MatrixRow> rows(5);
  append(rows[0], kDigits);
  rows[1].keys.push_back(fire(1.6f));
  append(rows[1], kUpper);
  rows[1].keys.insert(rows[1].keys.end(), {kUp, kDown, enter("RETURN", 1.4f)});
  rows[2].keys.push_back(control(1.8f));
  append(rows[2], kMiddle);
  rows[2].keys.insert(rows[2].keys.end(), {kLeft, kRight, fire(1.2f)});
  rows[3].keys.push_back(shift(2.3f));
  append(rows[3], kLower);
  rows[3].keys.push_back(shift(2.7f));
  rows[4].indent = 2.7f;
  rows[4].keys.push_back(space(2 * kFiveKeys - 1.0f));
  return rows;
}

} // namespace

const std::vector<MatrixRow>& keyboard_rows(bool tk2000) {
  static const std::vector<MatrixRow> kMultitech = multitech();
  static const std::vector<MatrixRow> kMicrodigital = microdigital();
  return tk2000 ? kMicrodigital : kMultitech;
}

} // namespace vitrine::cores::mpf2
