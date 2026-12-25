// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The matrix is Bit Corporation's own drawing's (sheet 6-4); the rows, the marks and the words are a photograph's of
// the machine.

#include "cores/bit90/keyboard.h"

namespace vitrine::cores::bit90 {
namespace {

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

MatrixKey key(int line, int bit, const char* control, const char* label, const char* shifted, const char* host,
              const char* word = "", float width = 1.0f, std::uint8_t look = kPlain) {
  return {control, label, shifted, word, line, bit, host, width, look};
}
MatrixKey gap(float width) {
  MatrixKey space;
  space.width = width;
  return space;
}

} // namespace

std::vector<MatrixRow> keyboard_rows() {
  return {
      {{key(0, 5, "Key 1", "1", "!", "1", "SAVE"), key(1, 5, "Key 2", "2", "\"", "2", "LOAD"),
        key(0, 2, "Key 3", "3", "#", "3", "EDIT"), key(1, 2, "Key 4", "4", "$", "4", "DELETE"),
        key(0, 6, "Key 5", "5", "%", "5", "RUN"), key(1, 6, "Key 6", "6", "&", "6", "STOP"),
        key(0, 1, "Key 7", "7", "'", "7", "CONT"), key(1, 1, "Key 8", "8", "(", "8", "MUSIC"),
        key(0, 7, "Key 9", "9", ")", "9", "TEMPO"), key(1, 7, "Key 0", "0", "", "0", "NEW"),
        key(0, 0, "Key -", "-", "=", "-", "OPEN"), key(1, 0, "Key ^", "^", "~", "=", "CLOSE"),
        key(0, 3, "Key \\", "\\", "|", "\\", "RENUM"), key(1, 3, "Key BS", "BS", "", "Backspace", "", 1.0f, kModifier),
        gap(0.9f), key(-1, 0, "Key Rst", "RST", "", "", "", 1.0f, MatrixKey::kAccent)},
       0.8f},
      {{key(2, 5, "Key Esc", "ESC", "", "End", "", 1.0f, kModifier), key(3, 5, "Key Q", "Q", "", "Q", "RESTORE"),
        key(2, 2, "Key W", "W", "", "W", "TO"), key(3, 2, "Key E", "E", "", "E", "ELSE"),
        key(2, 6, "Key R", "R", "", "R", "READ"), key(3, 6, "Key T", "T", "", "T", "THEN"),
        key(2, 1, "Key Y", "Y", "", "Y", "IF"), key(3, 1, "Key U", "U", "", "U", "PLOT"),
        key(2, 7, "Key I", "I", "", "I", "INPUT"), key(3, 7, "Key O", "O", "", "O", "ON"),
        key(2, 0, "Key P", "P", "", "P", "PRINT"), key(3, 0, "Key [", "[", "{", "[", "COPY"),
        key(2, 3, "Key ]", "]", "}", "]", "PLAY"), key(3, 3, "Key Rubout", "RUBOUT", "", "Home", "", 1.0f, kModifier),
        gap(0.2f), key(1, 4, "Key Del", "DEL", "", "Delete", "", 1.0f, kModifier),
        key(0, 4, "Key Ins", "INS", "", "Insert", "", 1.0f, kModifier)}},
      {{key(4, 5, "Key Caps", "CAPS LOWER", "", "Caps Lock", "", 1.0f, kModifier),
        key(5, 5, "Key A", "A", "", "A", "AUTO"), key(4, 2, "Key S", "S", "", "S", "STEP"),
        key(5, 2, "Key D", "D", "", "D", "DATA"), key(4, 6, "Key F", "F", "", "F", "FOR"),
        key(5, 6, "Key G", "G", "", "G", "GOTO"), key(4, 1, "Key H", "H", "", "H", "HOME"),
        key(5, 1, "Key J", "J", "", "J", "RNDM"), key(4, 7, "Key K", "K", "", "K", "CLEAR"),
        key(5, 7, "Key L", "L", "", "L", "LIST"), key(4, 0, "Key ;", ";", "+", ";", "PEEK("),
        key(5, 0, "Key :", ":", "*", "'", "POKE"), key(4, 3, "Key @", "@", "_", "`", "TAB("),
        key(5, 3, "Key Return", "RETURN", "", "Return", "", 1.0f, kModifier), gap(0.6f),
        key(2, 4, "Key Up", "▲", "", "Up", "", 1.0f, kModifier)},
       0.1f},
      {{key(7, 0, "Key Shift", "SHIFT", "", "Left Shift, Right Shift", "", 1.5f, kShift),
        key(6, 5, "Key Z", "Z", "", "Z", "TRACE"), key(6, 2, "Key X", "X", "", "X", "UNTRACE"),
        key(6, 6, "Key C", "C", "", "C", "CALL"), key(6, 1, "Key V", "V", "", "V", "RETURN"),
        key(6, 7, "Key B", "B", "", "B", "GOSUB"), key(6, 0, "Key N", "N", "", "N", "NEXT"),
        key(6, 3, "Key M", "M", "", "M", "REM"), key(6, 4, "Key ,", ",", "<", ",", "DEF"),
        key(5, 4, "Key .", ".", ">", ".", "DIM"), key(4, 4, "Key /", "/", "?", "/", "RND"),
        key(7, 0, "Key Shift", "SHIFT", "", "", "", 1.5f, kShift), gap(1.0f),
        key(7, 3, "Key Left", "◀", "", "Left", "", 1.0f, kModifier),
        key(3, 4, "Key Right", "▶", "", "Right", "", 1.0f, kModifier)}},
      {{key(7, 5, "Key Ctrl", "CTRL", "", "Left Ctrl, Right Ctrl", "", 1.5f, kShift),
        key(7, 2, "Key Basic", "BASIC", "", "Left Alt", "", 1.5f, kShift), gap(0.5f),
        key(7, 6, "Key Space", "SPACE", "", "Space", "", 6.0f, kModifier), gap(0.7f),
        key(7, 1, "Key Bit", "BIT", "", "Right Alt", "", 1.3f, kModifier),
        key(7, 7, "Key Fctn", "FCTN", "", "Tab", "", 1.3f, kShift), gap(1.7f),
        key(7, 4, "Key Down", "▼", "", "Down", "", 1.0f, kModifier)}}};
}

} // namespace vitrine::cores::bit90
