// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The contacts and what they write are those of the ROM's table (E300h) and of the routine that reads it (E5B0h). The
// rows and legends are the machine's, from Rama's photographs of one (Wikimedia Commons); neither shift has a legend.

#include "cores/orao/keyboard.h"

namespace vitrine::cores::orao {
namespace {

constexpr auto kAccent = MatrixKey::kAccent;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

} // namespace

const std::vector<MatrixRow>& keyboard_rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key 1", "1", "!", "", 8, 7, "1"},
        {"Key 2", "2", "\"", "", 9, 4, "2"},
        {"Key 3", "3", "#", "", 9, 5, "3"},
        {"Key 4", "4", "$", "", 5, 5, "4"},
        {"Key 5", "5", "%", "", 5, 4, "5"},
        {"Key 6", "6", "&", "", 4, 7, "6"},
        {"Key 7", "7", "'", "", 6, 7, "7"},
        {"Key 8", "8", "(", "", 7, 4, "8"},
        {"Key 9", "9", ")", "", 7, 5, "9"},
        {"Key 0", "0", "", "", 19, 5, "0"},
        {"Key -", "-", "=", "", 19, 4, "-"},
        {"Key ;", ";", "+", "", 18, 7, "="},
        {"Key :", ":", "*", "", 16, 7, "\\"},
        {"Key /", "/", "?", "", 17, 4, "/"},
        gap(1.0f),
        {"Key Left", "←", "", "", 0, 4, "Left, Backspace", 1.0f, kAccent},
        {"Key Up", "↑", "", "", 0, 5, "Up", 1.0f, kAccent}},
       0.2f},
      {{{"Key Q", "Q", "", "", 8, 5, "Q"},
        {"Key W", "W", "", "", 8, 6, "W"},
        {"Key E", "E", "", "", 8, 4, "E"},
        {"Key R", "R", "", "", 4, 4, "R"},
        {"Key T", "T", "", "", 4, 6, "T"},
        {"Key Z", "Z", "", "", 4, 5, "Z"},
        {"Key U", "U", "", "", 6, 6, "U"},
        {"Key I", "I", "", "", 6, 5, "I"},
        {"Key O", "O", "", "", 6, 4, "O"},
        {"Key P", "P", "", "", 18, 4, "P"},
        {"Key Š", "Š", "", "", 18, 6, "["},
        {"Key Đ", "Đ", "", "", 18, 5, "]"},
        {"Key @", "↑", "@", "", 17, 5, "`"},
        gap(1.5f),
        {"Key Down", "↓", "", "", 0, 6, "Down", 1.0f, kAccent},
        {"Key Right", "→", "", "", 0, 7, "Right", 1.0f, kAccent}},
       0.7f},
      {{{"Key Ctl", "CTL", "", "", 1, 5, "Left Ctrl, Right Ctrl", 1.0f, kShift},
        {"Key A", "A", "", "", 12, 5, "A"},
        {"Key S", "S", "", "", 12, 6, "S"},
        {"Key D", "D", "", "", 12, 4, "D"},
        {"Key F", "F", "", "", 14, 4, "F"},
        {"Key G", "G", "", "", 14, 6, "G"},
        {"Key H", "H", "", "", 14, 5, "H"},
        {"Key J", "J", "", "", 10, 5, "J"},
        {"Key K", "K", "", "", 10, 6, "K"},
        {"Key L", "L", "", "", 10, 4, "L"},
        {"Key Č", "Č", "", "", 16, 4, ";"},
        {"Key Ć", "Ć", "", "", 16, 5, "'"},
        {"Key Enter", "CR", "", "", 1, 4, "Return", 1.0f, kModifier}},
       0.0f},
      {{{"Key Shift", "", "", "", 3, 5, "Left Shift, Right Shift", 1.0f, kShift},
        {"Key Y", "Y", "", "", 12, 7, "Y"},
        {"Key X", "X", "", "", 13, 4, "X"},
        {"Key C", "C", "", "", 13, 5, "C"},
        {"Key V", "V", "", "", 15, 5, "V"},
        {"Key B", "B", "", "", 15, 4, "B"},
        {"Key N", "N", "", "", 14, 7, "N"},
        {"Key M", "M", "", "", 10, 7, "M"},
        {"Key ,", ",", "<", "", 11, 4, ","},
        {"Key .", ".", ">", "", 11, 5, "."},
        {"Key Ž", "Ž", "", "", 16, 6, "Page Up"},
        {"Key Shift", "", "", "", 3, 5, "Left Shift, Right Shift", 1.0f, kShift},
        gap(0.6f),
        {"Key PF1", "PF1", "", "", 2, 4, "Insert", 1.0f, kModifier},
        {"Key PF2", "PF2", "", "", 2, 5, "Delete", 1.0f, kModifier},
        {"Key PF3", "PF3", "", "", 2, 6, "Home", 1.0f, kModifier},
        {"Key PF4", "PF4", "", "", 2, 7, "End", 1.0f, kModifier}},
       0.55f},
      {{{"Key Space", "", "", "", 3, 4, "Space", 8.0f}},
       3.5f},
  };
  return kRows;
}

} // namespace vitrine::cores::orao
