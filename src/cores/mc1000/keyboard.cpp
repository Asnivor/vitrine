// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The matrix is MAME's (src/mame/cce/mc1000.cpp, BSD-3-Clause, Curt Coder), checked with the ROM; the rows and the words
// over the keys are a photograph's of the machine.

#include "cores/mc1000/keyboard.h"

namespace vitrine::cores::mc1000 {
namespace {

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

MatrixKey key(int line, int bit, const char* control, const char* label, const char* shifted, const char* host,
              const char* word = "", float width = 1.0f, std::uint8_t look = kPlain) {
  return {control, label, shifted, word, line, bit, host, width, look};
}

} // namespace

std::vector<MatrixRow> keyboard_rows() {
  return {
      {{key(1, 4, "Key 1", "1", "!", "1"), key(2, 4, "Key 2", "2", "\"", "2"), key(3, 4, "Key 3", "3", "#", "3"),
        key(4, 4, "Key 4", "4", "$", "4"), key(5, 4, "Key 5", "5", "%", "5"), key(6, 4, "Key 6", "6", "&", "6"),
        key(7, 4, "Key 7", "7", "'", "7"), key(0, 5, "Key 8", "8", "(", "8"), key(1, 5, "Key 9", "9", ")", "9"),
        key(0, 4, "Key 0", "0", "", "0"), key(5, 5, "Key -", "-", "=", "-"), key(0, 0, "Key @", "@", "", "="),
        key(7, 3, "Key Reset", "RESET", "", "End", "", 1.0f, kModifier)}},
      {{key(1, 2, "Key Q", "Q", "", "Q", "STOP"), key(7, 2, "Key W", "W", "", "W", "LOAD"),
        key(5, 0, "Key E", "E", "", "E", "PEEK"), key(2, 2, "Key R", "R", "", "R", "RUN"),
        key(4, 2, "Key T", "T", "", "T", "TLOAD"), key(1, 3, "Key Y", "Y", "", "Y", "PLOT"),
        key(5, 2, "Key U", "U", "", "U", "SAVE"), key(1, 1, "Key I", "I", "", "I", "INPUT"),
        key(7, 1, "Key O", "O", "", "O", "CONT"), key(0, 2, "Key P", "P", "", "P", "PRINT"),
        key(6, 3, "Key ^", "↑", "", "[, Up"), key(3, 3, "Key Return", "RETURN", "", "Return", "", 1.25f, kModifier)},
       0.4f},
      {{key(1, 0, "Key A", "A", "", "A", "READ"), key(3, 2, "Key S", "S", "", "S", "STEP"),
        key(4, 0, "Key D", "D", "", "D", "DATA"), key(6, 0, "Key F", "F", "", "F", "FOR"),
        key(7, 0, "Key G", "G", "", "G", "GOTO"), key(0, 1, "Key H", "H", "", "H", "HOME"),
        key(2, 1, "Key J", "J", "", "J", "THEN"), key(3, 1, "Key K", "K", "", "K", "POKE"),
        key(4, 1, "Key L", "L", "", "L", "LIST"), key(3, 5, "Key ;", ";", "+", ";"),
        key(2, 5, "Key :", ":", "*", "'"),
        key(kModifierLine, 7, "Key Ctrl", "CTRL", "", "Left Ctrl, Right Ctrl", "", 1.0f, kShift)},
       0.65f},
      {{key(kModifierLine, 6, "Key Shift", "SHIFT", "", "Left Shift, Right Shift", "", 1.0f, kShift),
        key(2, 3, "Key Z", "Z", "", "Z", "RETURN"), key(0, 3, "Key X", "X", "", "X", "NEXT"),
        key(3, 0, "Key C", "C", "", "C", "CLEAR"), key(6, 2, "Key V", "V", "", "V", "RESTORE"),
        key(2, 0, "Key B", "B", "", "B", "GOSUB"), key(6, 1, "Key N", "N", "", "N", "SOUND"),
        key(5, 1, "Key M", "M", "", "M", "DIM"), key(4, 5, "Key ,", ",", "<", ","), key(6, 5, "Key .", ".", ">", "."),
        key(7, 5, "Key /", "/", "?", "/"),
        key(5, 3, "Key Rubout", "RUBOUT", "", "Backspace, Delete, Left", "", 1.0f, kModifier),
        key(4, 3, "Key Space", "SPACE", "", "Space", "", 1.0f, kModifier)}}};
}

} // namespace vitrine::cores::mc1000
