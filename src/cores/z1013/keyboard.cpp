// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/z1013/keyboard.h"

#include <array>
#include <initializer_list>
#include <utility>

namespace vitrine::cores::z1013 {
namespace {

// A key by its place in the monitor's code table (eight to a column), as the later keyboards number them.
MatrixKey key(int code, const char* control, const char* label, const char* shifted, const char* host,
              float width = 1.0f, std::uint8_t look = MatrixKey::kPlain) {
  return {control, label, shifted, "", code / 8, code % 8, host, width, look};
}

// The membrane keyboard glued to the board: each letter key has a character of S1 (top left) and S2 (top right);
// S3 gives the lower-case letter and S4 the control code. Its keys run down the columns of the matrix.
std::vector<MatrixRow> membrane_rows() {
  const auto cell = [](int column, int row, const char* control, const char* label, const char* first,
                       const char* second, const char* host, std::uint8_t look = MatrixKey::kPlain) {
    return MatrixKey{control, label, first, second, column, row, host, 1.0f, look};
  };
  constexpr auto kShift = MatrixKey::kShift;
  constexpr auto kModifier = MatrixKey::kModifier;
  return {
      {{cell(0, 0, "Key @", "@", "X", "", "`"), cell(1, 0, "Key A", "A", "Y", "", "A"),
        cell(2, 0, "Key B", "B", "Z", "", "B"), cell(3, 0, "Key C", "C", "[", "{", "C"),
        cell(4, 0, "Key D", "D", "\\", "|", "D"), cell(5, 0, "Key E", "E", "]", "}", "E"),
        cell(6, 0, "Key F", "F", "^", "~", "F"), cell(7, 0, "Key G", "G", "_", "", "G")}},
      {{cell(0, 1, "Key H", "H", "0", "", "H"), cell(1, 1, "Key I", "I", "1", "!", "I"),
        cell(2, 1, "Key J", "J", "2", "\"", "J"), cell(3, 1, "Key K", "K", "3", "#", "K"),
        cell(4, 1, "Key L", "L", "4", "$", "L"), cell(5, 1, "Key M", "M", "5", "%", "M"),
        cell(6, 1, "Key N", "N", "6", "&", "N"), cell(7, 1, "Key O", "O", "7", "'", "O")}},
      {{cell(0, 2, "Key P", "P", "8", "(", "P"), cell(1, 2, "Key Q", "Q", "9", ")", "Q"),
        cell(2, 2, "Key R", "R", ":", "*", "R"), cell(3, 2, "Key S", "S", ";", "+", "S"),
        cell(4, 2, "Key T", "T", "<", ",", "T"), cell(5, 2, "Key U", "U", "=", "-", "U"),
        cell(6, 2, "Key V", "V", ">", ".", "V"), cell(7, 2, "Key W", "W", "?", "/", "W")}},
      {{cell(0, 3, "Key S1", "S 1", "", "", "1, Left Shift", kShift),
        cell(1, 3, "Key S2", "S 2", "", "", "2, Right Shift", kShift),
        cell(2, 3, "Key S3", "S 3", "", "", "3, Left Alt", kShift),
        cell(3, 3, "Key S4", "S 4", "", "", "4, Left Ctrl", kShift),
        cell(4, 3, "Key Left", "←", "", "", "Left, Backspace", kModifier),
        cell(5, 3, "Key Space", "␣", "", "", "Space", kModifier),
        cell(6, 3, "Key Right", "→", "", "", "Right", kModifier),
        cell(7, 3, "Key Enter", "Ent", "", "", "Return", kModifier)}},
  };
}

// The typewriter keyboard of the A.2 monitor (the manual's figure 2.1; its matrix is figure 2.2).
std::vector<MatrixRow> matrix_8x8_rows() {
  constexpr auto kShift = MatrixKey::kShift;
  constexpr auto kModifier = MatrixKey::kModifier;
  return {
      {{key(46, "Key \\", "\\", "|", "\\"), key(0, "Key 1", "1", "!", "1"), key(4, "Key 2", "2", "\"", "2"),
        key(8, "Key 3", "3", "#", "3"), key(12, "Key 4", "4", "$", "4"), key(16, "Key 5", "5", "%", "5"),
        key(20, "Key 6", "6", "&", "6"), key(24, "Key 7", "7", "'", "7"), key(28, "Key 8", "8", "(", "8"),
        key(32, "Key 9", "9", ")", "9"), key(36, "Key 0", "0", "", "0"), key(40, "Key -", "-", "=", "-"),
        key(43, "Key ^", "^", "~", "="), key(48, "Key Graphic", "GRAPH", "", "Tab", 1.0f, kModifier)}},
      {{key(53, "Key Ctrl", "CTRL", "", "Left Ctrl, Right Ctrl", 1.25f, kShift), key(1, "Key Q", "Q", "", "Q"),
        key(5, "Key W", "W", "", "W"), key(9, "Key E", "E", "", "E"), key(13, "Key R", "R", "", "R"),
        key(17, "Key T", "T", "", "T"), key(21, "Key Z", "Z", "", "Z"), key(25, "Key U", "U", "", "U"),
        key(29, "Key I", "I", "", "I"), key(33, "Key O", "O", "", "O"), key(37, "Key P", "P", "", "P"),
        key(41, "Key @", "@", "`", "`"), key(44, "Key [", "[", "{", "[")}},
      {{key(63, "Key Shift Lock", "LOCK", "", "CapsLock", 1.25f, kModifier), key(2, "Key A", "A", "", "A"),
        key(6, "Key S", "S", "", "S"), key(10, "Key D", "D", "", "D"), key(14, "Key F", "F", "", "F"),
        key(18, "Key G", "G", "", "G"), key(22, "Key H", "H", "", "H"), key(26, "Key J", "J", "", "J"),
        key(30, "Key K", "K", "", "K"), key(34, "Key L", "L", "", "L"), key(38, "Key +", "+", ";", ";"),
        key(42, "Key *", "*", ":", "'"), key(45, "Key ]", "]", "}", "]"),
        key(49, "Key Enter", "ENT", "", "Return", 1.25f, kModifier)},
       0.25f},
      {{key(62, "Key Shift", "SHIFT", "", "Left Shift, Right Shift", 1.25f, kShift),
        key(47, "Key _", "_", "■", "Insert"), key(3, "Key Y", "Y", "", "Y"), key(7, "Key X", "X", "", "X"),
        key(11, "Key C", "C", "", "C"), key(15, "Key V", "V", "", "V"), key(19, "Key B", "B", "", "B"),
        key(23, "Key N", "N", "", "N"), key(27, "Key M", "M", "", "M"), key(31, "Key ,", ",", "<", ","),
        key(35, "Key .", ".", ">", "."), key(39, "Key /", "/", "?", "/"),
        key(62, "Key Shift", "SHIFT", "", "Left Shift, Right Shift", 1.25f, kShift)}},
      {{key(54, "Key Up", "↑", "", "Up"), key(50, "Key Left", "←", "", "Left, Backspace"),
        key(52, "Key Space", "", "", "Space", 8.0f), key(51, "Key Right", "→", "", "Right"),
        key(55, "Key Down", "↓", "", "Down")},
       1.5f},
  };
}

// The four office keyboards. Their matrices are the monitors' own code tables (&F9EC, and &FA4C with SHIFT), and the
// function keys those of the table at &F9CE. The K7659's rows are its author's position list; the others are laid out
// alike, since only their matrices are known.
std::vector<MatrixRow> k7659_rows() {
  return {
      {{key(67, "Key Monitor", "Monitor", "", "", 1.5f, MatrixKey::kAccent),
        key(68, "Key Esc", "Esc", "", "Escape", 1.0f, MatrixKey::kAccent),
        key(69, "Key {", "{", "", "", 1.0f, MatrixKey::kAccent),
        key(70, "Key }", "}", "", "", 1.0f, MatrixKey::kAccent),
        key(80, "Key Tab", "Tab", "", "Tab", 1.0f, MatrixKey::kAccent),
        key(71, "Key J 0100", "J 0100", "", "", 1.0f, MatrixKey::kAccent),
        key(72, "Key J 0200", "J 0200", "", "", 1.0f, MatrixKey::kAccent),
        key(73, "Key J 0300", "J 0300", "", "", 1.0f, MatrixKey::kAccent),
        key(74, "Key Copy", "Copy", "", "", 1.0f, MatrixKey::kAccent),
        key(75, "Key Run", "Run", "", "", 1.0f, MatrixKey::kAccent),
        key(76, "Key ^Y", "^Y", "", "", 1.0f, MatrixKey::kAccent),
        key(77, "Key Ins", "Ins", "", "Insert", 1.0f, MatrixKey::kAccent),
        key(78, "Key ^P", "^P", "", "", 1.0f, MatrixKey::kAccent),
        key(79, "Key Break", "Break", "", "End", 1.0f, MatrixKey::kAccent)}},
      {{key(82, "Key Graphic", "Graphic", "", "", 1.0f, MatrixKey::kAccent),
        key(83, "Key Hardcopy", "Hardcopy", "", "", 1.0f, MatrixKey::kAccent),
        key(84, "Key Slow", "Slow", "", "", 1.0f, MatrixKey::kAccent),
        key(85, "Key Click", "Click", "", "", 1.0f, MatrixKey::kAccent),
        key(87, "Key ^\\", "^\\", "", "", 1.0f, MatrixKey::kAccent),
        key(88, "Key ^]", "^]", "", "", 1.0f, MatrixKey::kAccent),
        key(92, "Key ^E", "^E", "", "", 1.0f, MatrixKey::kAccent),
        key(94, "Key ^A", "^A", "", "", 1.0f, MatrixKey::kAccent)}},
      {{key(46, "Key ^", "^", "|", "PageUp"), key(0, "Key 1", "1", "!", "1"), key(4, "Key 2", "2", "\"", "2"),
        key(8, "Key 3", "3", "@", "3"), key(12, "Key 4", "4", "$", "4"), key(16, "Key 5", "5", "%", "5"),
        key(20, "Key 6", "6", "&", "6"), key(24, "Key 7", "7", "/", "7"), key(28, "Key 8", "8", "(", "8"),
        key(32, "Key 9", "9", ")", "9"), key(36, "Key 0", "0", "=", "0"), key(40, "Key ~", "~", "?", "PageDown"),
        key(43, "Key <", "<", "[", "Keypad *"), key(48, "Key >", ">", "]", "Keypad /"),
        key(66, "Key List", "List", "", "", 1.0f, MatrixKey::kAccent)}},
      {{key(53, "Key Shift Lock", "LOCK", "", "CapsLock", 1.5f, MatrixKey::kModifier), key(1, "Key Q", "Q", "", "Q"),
        key(5, "Key W", "W", "", "W"), key(9, "Key E", "E", "", "E"), key(13, "Key R", "R", "", "R"),
        key(17, "Key T", "T", "", "T"), key(21, "Key Z", "Z", "", "Z"), key(25, "Key U", "U", "", "U"),
        key(29, "Key I", "I", "", "I"), key(33, "Key O", "O", "", "O"), key(37, "Key P", "P", "", "P"),
        key(41, "Key ]", "]", "}", "]"), key(44, "Key +", "+", "*", "="),
        key(65, "Key Del", "Del", "", "Delete", 1.0f, MatrixKey::kAccent)}},
      {{key(57, "Key Ctrl", "CTRL", "", "Left Ctrl, Right Ctrl", 1.5f, MatrixKey::kShift),
        key(2, "Key A", "A", "", "A"), key(6, "Key S", "S", "", "S"), key(10, "Key D", "D", "", "D"),
        key(14, "Key F", "F", "", "F"), key(18, "Key G", "G", "", "G"), key(22, "Key H", "H", "", "H"),
        key(26, "Key J", "J", "", "J"), key(30, "Key K", "K", "", "K"), key(34, "Key L", "L", "", "L"),
        key(38, "Key \\", "\\", "|", "\\"), key(42, "Key [", "[", "{", "["), key(45, "Key #", "#", "'", "'"),
        key(49, "Key Enter", "ENTER", "", "Return", 2.0f, MatrixKey::kModifier)}},
      {{key(56, "Key Shift", "SHIFT", "", "Left Shift, Right Shift", 1.75f, MatrixKey::kShift),
        key(47, "Key @", "@", "\\", "`"), key(3, "Key Y", "Y", "", "Y"), key(7, "Key X", "X", "", "X"),
        key(11, "Key C", "C", "", "C"), key(15, "Key V", "V", "", "V"), key(19, "Key B", "B", "", "B"),
        key(23, "Key N", "N", "", "N"), key(27, "Key M", "M", "", "M"), key(31, "Key ,", ",", ";", ","),
        key(35, "Key .", ".", ":", "."), key(39, "Key -", "-", "_", "-"),
        key(56, "Key Shift", "SHIFT", "", "Left Shift, Right Shift", 1.75f, MatrixKey::kShift)}},
      {{key(54, "Key Down", "↓", "", "Down", 1.0f, MatrixKey::kPlain),
        key(50, "Key Up", "↑", "", "Up", 1.0f, MatrixKey::kPlain),
        key(52, "Key Space", "", "", "Space", 6.0f, MatrixKey::kPlain),
        key(51, "Key Left", "←", "", "Left, Backspace", 1.0f, MatrixKey::kPlain),
        key(55, "Key Right", "→", "", "Right", 1.0f, MatrixKey::kPlain)}},
  };
}

std::vector<MatrixRow> k7652_rows() {
  return {
      {{key(70, "Key Esc", "Esc", "^X", "Escape", 1.0f, MatrixKey::kAccent),
        key(71, "Key ^[", "^[", "^Y", "", 1.0f, MatrixKey::kAccent),
        key(66, "Key Break", "Break", "", "End", 1.0f, MatrixKey::kAccent),
        key(67, "Key Monitor", "Monitor", "J 0200", "", 1.5f, MatrixKey::kAccent),
        key(64, "Key Slow", "Slow", "J 0100", "", 1.0f, MatrixKey::kAccent),
        key(46, "Key Graphic", "Graphic", "J 0300", "", 1.0f, MatrixKey::kAccent)}},
      {{key(68, "Key P1", "P1", "", "", 1.0f, MatrixKey::kAccent),
        key(69, "Key P2", "P2", "", "", 1.0f, MatrixKey::kAccent),
        key(72, "Key P3", "P3", "", "", 1.0f, MatrixKey::kAccent),
        key(73, "Key P4", "P4", "", "", 1.0f, MatrixKey::kAccent),
        key(74, "Key P5", "P5", "", "", 1.0f, MatrixKey::kAccent),
        key(75, "Key P6", "P6", "", "", 1.0f, MatrixKey::kAccent),
        key(76, "Key P7", "P7", "", "", 1.0f, MatrixKey::kAccent),
        key(77, "Key P8", "P8", "", "", 1.0f, MatrixKey::kAccent),
        key(78, "Key P9", "P9", "", "", 1.0f, MatrixKey::kAccent),
        key(79, "Key P10", "P10", "", "", 1.0f, MatrixKey::kAccent)}},
      {{key(0, "Key 1", "1", "!", "1"), key(4, "Key 2", "2", "\"", "2"), key(8, "Key 3", "3", "@", "3"),
        key(12, "Key 4", "4", "$", "4"), key(16, "Key 5", "5", "%", "5"), key(20, "Key 6", "6", "&", "6"),
        key(24, "Key 7", "7", "/", "7"), key(28, "Key 8", "8", "(", "8"), key(32, "Key 9", "9", ")", "9"),
        key(36, "Key 0", "0", "=", "0"), key(40, "Key ~", "~", "?", "PageDown")}},
      {{key(53, "Key Shift Lock", "LOCK", "", "CapsLock", 1.5f, MatrixKey::kModifier), key(1, "Key Q", "Q", "", "Q"),
        key(5, "Key W", "W", "", "W"), key(9, "Key E", "E", "", "E"), key(13, "Key R", "R", "", "R"),
        key(17, "Key T", "T", "", "T"), key(21, "Key Z", "Z", "", "Z"), key(25, "Key U", "U", "", "U"),
        key(29, "Key I", "I", "", "I"), key(33, "Key O", "O", "", "O"), key(37, "Key P", "P", "", "P"),
        key(41, "Key ]", "]", "}", "]"), key(44, "Key +", "+", "*", "="),
        key(65, "Key Del", "Del", "Click", "Delete", 1.0f, MatrixKey::kAccent)}},
      {{key(57, "Key Ctrl", "CTRL", "", "Left Ctrl, Right Ctrl", 1.5f, MatrixKey::kShift),
        key(2, "Key A", "A", "", "A"), key(6, "Key S", "S", "", "S"), key(10, "Key D", "D", "", "D"),
        key(14, "Key F", "F", "", "F"), key(18, "Key G", "G", "", "G"), key(22, "Key H", "H", "", "H"),
        key(26, "Key J", "J", "", "J"), key(30, "Key K", "K", "", "K"), key(34, "Key L", "L", "", "L"),
        key(38, "Key \\", "\\", "|", "\\"), key(42, "Key [", "[", "{", "["), key(43, "Key '", "'", "^", "'"),
        key(45, "Key #", "#", "'", "'"), key(49, "Key Enter", "ENTER", "", "Return", 2.0f, MatrixKey::kModifier)}},
      {{key(56, "Key Shift", "SHIFT", "", "Left Shift, Right Shift", 1.75f, MatrixKey::kShift),
        key(47, "Key @", "@", "", "`"), key(3, "Key Y", "Y", "", "Y"), key(7, "Key X", "X", "", "X"),
        key(11, "Key C", "C", "", "C"), key(15, "Key V", "V", "", "V"), key(19, "Key B", "B", "", "B"),
        key(23, "Key N", "N", "", "N"), key(27, "Key M", "M", "", "M"), key(31, "Key ,", ",", ";", ","),
        key(35, "Key .", ".", ":", "."), key(39, "Key -", "-", "_", "-"), key(48, "Key >", ">", "<", "Keypad /"),
        key(56, "Key Shift", "SHIFT", "", "Left Shift, Right Shift", 1.75f, MatrixKey::kShift)}},
      {{key(54, "Key Down", "↓", "", "Down", 1.0f, MatrixKey::kPlain),
        key(50, "Key Up", "↑", "", "Up", 1.0f, MatrixKey::kPlain),
        key(52, "Key Space", "", "", "Space", 6.0f, MatrixKey::kPlain),
        key(51, "Key Left", "←", "", "Left, Backspace", 1.0f, MatrixKey::kPlain),
        key(55, "Key Right", "→", "", "Right", 1.0f, MatrixKey::kPlain)}},
  };
}

std::vector<MatrixRow> k7669_rows() {
  return {
      {{key(79, "Key Esc", "Esc", "", "Escape", 1.0f, MatrixKey::kAccent),
        key(66, "Key Monitor", "Monitor", "", "", 1.5f, MatrixKey::kAccent),
        key(74, "Key J 0100", "J 0100", "", "", 1.0f, MatrixKey::kAccent),
        key(82, "Key J 0200", "J 0200", "", "", 1.0f, MatrixKey::kAccent),
        key(90, "Key J 0300", "J 0300", "", "", 1.0f, MatrixKey::kAccent),
        key(64, "Key Copy", "Copy", "", "", 1.0f, MatrixKey::kAccent),
        key(72, "Key Hardcopy", "Hardcopy", "", "", 1.0f, MatrixKey::kAccent),
        key(71, "Key Click", "Click", "", "", 1.0f, MatrixKey::kAccent),
        key(68, "Key Graphic", "Graphic", "Slow", "", 1.0f, MatrixKey::kAccent),
        key(43, "Key Break", "Break", "", "End", 1.0f, MatrixKey::kAccent)}},
      {{key(73, "Key ^_", "^_", "", "", 1.0f, MatrixKey::kAccent),
        key(75, "Key Tab", "Tab", "", "Tab", 1.0f, MatrixKey::kAccent),
        key(76, "Key ^D", "^D", "", "", 1.0f, MatrixKey::kAccent),
        key(77, "Key ^N", "^N", "", "", 1.0f, MatrixKey::kAccent),
        key(78, "Key ^V", "^V", "", "", 1.0f, MatrixKey::kAccent),
        key(80, "Key ^]", "^]", "", "", 1.0f, MatrixKey::kAccent),
        key(81, "Key ^E", "^E", "", "", 1.0f, MatrixKey::kAccent),
        key(83, "Key ^W", "^W", "", "", 1.0f, MatrixKey::kAccent),
        key(84, "Key P1", "P1", "", "", 1.0f, MatrixKey::kAccent),
        key(85, "Key P2", "P2", "", "", 1.0f, MatrixKey::kAccent),
        key(86, "Key P3", "P3", "", "", 1.0f, MatrixKey::kAccent),
        key(87, "Key ^Z", "^Z", "", "", 1.0f, MatrixKey::kAccent),
        key(88, "Key ^\\", "^\\", "", "", 1.0f, MatrixKey::kAccent),
        key(89, "Key ^A", "^A", "", "", 1.0f, MatrixKey::kAccent)}},
      {{key(0, "Key 1", "1", "!", "1"), key(4, "Key 2", "2", "\"", "2"), key(8, "Key 3", "3", "`", "3"),
        key(12, "Key 4", "4", "$", "4"), key(16, "Key 5", "5", "%", "5"), key(20, "Key 6", "6", "&", "6"),
        key(24, "Key 7", "7", "/", "7"), key(28, "Key 8", "8", "(", "8"), key(32, "Key 9", "9", ")", "9"),
        key(36, "Key 0", "0", "=", "0"), key(40, "Key -", "-", "+", "-"), key(47, "Key ~", "~", "^", "PageDown"),
        key(65, "Key Ins", "Ins", "", "Insert", 1.0f, MatrixKey::kAccent)}},
      {{key(49, "Key Shift Lock", "LOCK", "", "CapsLock", 1.5f, MatrixKey::kModifier), key(1, "Key Q", "Q", "", "Q"),
        key(5, "Key W", "W", "", "W"), key(9, "Key E", "E", "", "E"), key(13, "Key R", "R", "", "R"),
        key(17, "Key T", "T", "", "T"), key(21, "Key Z", "Z", "", "Z"), key(25, "Key U", "U", "", "U"),
        key(29, "Key I", "I", "", "I"), key(33, "Key O", "O", "", "O"), key(37, "Key P", "P", "", "P"),
        key(52, "Key [", "[", "{", "["), key(53, "Key ]", "]", "}", "]"),
        key(50, "Key ^P", "^P", "", "", 1.0f, MatrixKey::kAccent),
        key(51, "Key Del", "Del", "", "Delete", 1.0f, MatrixKey::kAccent)}},
      {{key(57, "Key Ctrl", "CTRL", "", "Left Ctrl, Right Ctrl", 1.5f, MatrixKey::kShift),
        key(2, "Key A", "A", "", "A"), key(6, "Key S", "S", "", "S"), key(10, "Key D", "D", "", "D"),
        key(14, "Key F", "F", "", "F"), key(18, "Key G", "G", "", "G"), key(22, "Key H", "H", "", "H"),
        key(26, "Key J", "J", "", "J"), key(30, "Key K", "K", "", "K"), key(34, "Key L", "L", "", "L"),
        key(39, "Key ;", ";", "?", ";"), key(45, "Key :", ":", "*", ";"), key(48, "Key #", "#", "'", "'"),
        key(54, "Key Enter", "ENTER", "", "Return", 2.0f, MatrixKey::kModifier)}},
      {{key(56, "Key Shift", "SHIFT", "", "Left Shift, Right Shift", 1.75f, MatrixKey::kShift),
        key(69, "Key \\", "\\", "|", "\\"), key(3, "Key Y", "Y", "", "Y"), key(7, "Key X", "X", "", "X"),
        key(11, "Key C", "C", "", "C"), key(15, "Key V", "V", "", "V"), key(19, "Key B", "B", "", "B"),
        key(23, "Key N", "N", "", "N"), key(27, "Key M", "M", "", "M"), key(31, "Key ,", ",", "<", ","),
        key(35, "Key .", ".", ">", "."), key(44, "Key _", "_", "", "Keypad -"), key(67, "Key @", "@", "@", "`"),
        key(56, "Key Shift", "SHIFT", "", "Left Shift, Right Shift", 1.75f, MatrixKey::kShift)}},
      {{key(42, "Key Down", "↓", "", "Down", 1.0f, MatrixKey::kPlain),
        key(41, "Key Up", "↑", "", "Up", 1.0f, MatrixKey::kPlain),
        key(55, "Key Space", "", "", "Space", 6.0f, MatrixKey::kPlain),
        key(38, "Key Left", "←", "", "Left, Backspace", 1.0f, MatrixKey::kPlain),
        key(46, "Key Right", "→", "", "Right", 1.0f, MatrixKey::kPlain),
        key(91, "Key ^U", "^U", "", "", 1.0f, MatrixKey::kAccent),
        key(92, "Key ^T", "^T", "", "", 1.0f, MatrixKey::kAccent),
        key(93, "Key ^L", "^L", "", "", 1.0f, MatrixKey::kAccent),
        key(94, "Key ^^", "^^", "", "", 1.0f, MatrixKey::kAccent),
        key(95, "Key P4", "P4", "", "", 1.0f, MatrixKey::kAccent)}},
  };
}

std::vector<MatrixRow> s6009_rows() {
  return {
      {{key(26, "Key Esc", "Esc", "", "Escape", 1.0f, MatrixKey::kAccent),
        key(42, "Key Monitor", "Monitor", "", "", 1.5f, MatrixKey::kAccent),
        key(40, "Key J 0100", "J 0100", "", "", 1.0f, MatrixKey::kAccent),
        key(23, "Key J 0200", "J 0200", "", "", 1.0f, MatrixKey::kAccent),
        key(22, "Key J 0300", "J 0300", "", "", 1.0f, MatrixKey::kAccent),
        key(41, "Key Copy", "Copy", "", "", 1.0f, MatrixKey::kAccent),
        key(45, "Key Hardcopy", "Hardcopy", "", "", 1.0f, MatrixKey::kAccent),
        key(46, "Key Click", "Click", "", "", 1.0f, MatrixKey::kAccent),
        key(51, "Key Slow", "Slow", "", "", 1.0f, MatrixKey::kAccent),
        key(47, "Key Graphic", "Graphic", "", "", 1.0f, MatrixKey::kAccent),
        key(4, "Key Break", "Break", "", "End", 1.0f, MatrixKey::kAccent)}},
      {{key(3, "Key ^E", "^E", "", "", 1.0f, MatrixKey::kAccent),
        key(20, "Key ^T", "^T", "", "", 1.0f, MatrixKey::kAccent),
        key(21, "Key ^A", "^A", "", "", 1.0f, MatrixKey::kAccent),
        key(24, "Key ^U", "^U", "", "", 1.0f, MatrixKey::kAccent),
        key(27, "Key ^V", "^V", "", "", 1.0f, MatrixKey::kAccent),
        key(28, "Key ^P", "^P", "", "", 1.0f, MatrixKey::kAccent),
        key(29, "Key ^R", "^R", "", "", 1.0f, MatrixKey::kAccent),
        key(31, "Key ^^", "^^", "", "", 1.0f, MatrixKey::kAccent),
        key(5, "Key P1", "P1", "", "", 1.0f, MatrixKey::kAccent),
        key(6, "Key P2", "P2", "", "", 1.0f, MatrixKey::kAccent),
        key(8, "Key P3", "P3", "", "", 1.0f, MatrixKey::kAccent),
        key(9, "Key P4", "P4", "", "", 1.0f, MatrixKey::kAccent),
        key(10, "Key P5", "P5", "", "", 1.0f, MatrixKey::kAccent),
        key(11, "Key P6", "P6", "", "", 1.0f, MatrixKey::kAccent),
        key(12, "Key P7", "P7", "", "", 1.0f, MatrixKey::kAccent),
        key(13, "Key P8", "P8", "", "", 1.0f, MatrixKey::kAccent)}},
      {{key(70, "Key 1", "1", "!", "1"), key(69, "Key 2", "2", "@", "2"), key(68, "Key 3", "3", "#", "3"),
        key(67, "Key 4", "4", "$", "4"), key(66, "Key 5", "5", "%", "5"), key(65, "Key 6", "6", "^", "6"),
        key(64, "Key 7", "7", "&", "7"), key(55, "Key 8", "8", "*", "8"), key(54, "Key 9", "9", "(", "9"),
        key(71, "Key 0", "0", ")", "0"), key(53, "Key -", "-", "_", "-"), key(52, "Key =", "=", "+", "="),
        key(30, "Key Del", "Del", "", "Delete", 1.0f, MatrixKey::kAccent)}},
      {{key(44, "Key Shift Lock", "LOCK", "", "CapsLock", 1.5f, MatrixKey::kModifier), key(89, "Key Q", "Q", "", "Q"),
        key(75, "Key W", "W", "", "W"), key(37, "Key E", "E", "", "E"), key(88, "Key R", "R", "", "R"),
        key(78, "Key T", "T", "", "T"), key(72, "Key Z", "Z", "", "Z"), key(77, "Key U", "U", "", "U"),
        key(33, "Key I", "I", "", "I"), key(91, "Key O", "O", "", "O"), key(90, "Key P", "P", "", "P"),
        key(50, "Key [", "[", "{", "["), key(49, "Key ]", "]", "}", "]"), key(18, "Key \\", "\\", "|", "\\")}},
      {{key(57, "Key Ctrl", "CTRL", "", "Left Ctrl, Right Ctrl", 1.5f, MatrixKey::kShift),
        key(81, "Key A", "A", "", "A"), key(79, "Key S", "S", "", "S"), key(38, "Key D", "D", "", "D"),
        key(36, "Key F", "F", "", "F"), key(35, "Key G", "G", "", "G"), key(34, "Key H", "H", "", "H"),
        key(32, "Key J", "J", "", "J"), key(95, "Key K", "K", "", "K"), key(94, "Key L", "L", "", "L"),
        key(48, "Key ;", ";", ":", ";"), key(87, "Key '", "'", "\"", "'"),
        key(16, "Key Enter", "ENTER", "", "Return", 2.0f, MatrixKey::kModifier)}},
      {{key(56, "Key Shift", "SHIFT", "", "Left Shift, Right Shift", 1.75f, MatrixKey::kShift),
        key(73, "Key Y", "Y", "", "Y"), key(74, "Key X", "X", "", "X"), key(39, "Key C", "C", "", "C"),
        key(76, "Key V", "V", "", "V"), key(80, "Key B", "B", "", "B"), key(92, "Key N", "N", "", "N"),
        key(93, "Key M", "M", "", "M"), key(85, "Key ,", ",", "<", ","), key(84, "Key .", ".", ">", "."),
        key(83, "Key /", "/", "?", "/"),
        key(56, "Key Shift", "SHIFT", "", "Left Shift, Right Shift", 1.75f, MatrixKey::kShift)}},
      {{key(2, "Key Down", "↓", "", "Down", 1.0f, MatrixKey::kPlain),
        key(0, "Key Up", "↑", "", "Up", 1.0f, MatrixKey::kPlain),
        key(7, "Key Space", "", "", "Space", 6.0f, MatrixKey::kPlain),
        key(1, "Key Left", "←", "", "Left, Backspace", 1.0f, MatrixKey::kPlain),
        key(25, "Key Right", "→", "", "Right", 1.0f, MatrixKey::kPlain)}},
  };
}

std::vector<MatrixRow> rows_of(KeyboardKind kind) {
  switch (kind) {
  case KeyboardKind::Membrane:
    return membrane_rows();
  case KeyboardKind::Matrix8x8:
    return matrix_8x8_rows();
  case KeyboardKind::K7659:
    return k7659_rows();
  case KeyboardKind::K7652:
    return k7652_rows();
  case KeyboardKind::K7669:
    return k7669_rows();
  case KeyboardKind::S6009:
    return s6009_rows();
  }
  return {};
}

} // namespace

KeyboardKind keyboard_kind(std::string_view id) {
  static constexpr std::array<std::pair<std::string_view, KeyboardKind>, 6> kKinds = {{
      {"membrane", KeyboardKind::Membrane},
      {"8x8", KeyboardKind::Matrix8x8},
      {"k7659", KeyboardKind::K7659},
      {"k7652", KeyboardKind::K7652},
      {"k7669", KeyboardKind::K7669},
      {"s6009", KeyboardKind::S6009},
  }};
  for (const auto& [name, kind] : kKinds) {
    if (name == id) {
      return kind;
    }
  }
  return KeyboardKind::Membrane;
}

const char* keyboard_shape(KeyboardKind kind) {
  return kind == KeyboardKind::Membrane ? "z1013-membrane" : "z1013-keys";
}

Keyboard::Keyboard(emu::ControllerDefinition& controller, KeyboardKind kind)
    : kind_(kind), matrix_(controller, rows_of(kind)) {}

void Keyboard::select(std::uint8_t value) {
  column_ = value & 0x0F;
  switch (column_) {
  case kSetHardcopyLamp:
    hardcopy_lamp_ = true;
    break;
  case kSetShiftLockLamp:
    shift_lock_lamp_ = true;
    break;
  case kResetLamps:
    hardcopy_lamp_ = false;
    shift_lock_lamp_ = false;
    break;
  default:
    break;
  }
}

std::uint8_t Keyboard::rows(bool upper_half) const {
  if (has_decoder()) {
    return encoded_rows();
  }
  if (column_ > 7) {
    return 0x0F;
  }
  // Only the 8x8 keyboard has a switch between its halves, worked by port B's fourth bit; the membrane has four rows.
  const std::uint32_t keys = matrix_.line(column_);
  const bool upper = upper_half && kind_ == KeyboardKind::Matrix8x8;
  return static_cast<std::uint8_t>(~(upper ? keys >> 4 : keys) & 0x0F);
}

// The office keyboards: a diode coder turns the row into its number (from 1), negated, and the codes of several keys
// run together. SHIFT (7) and CTRL (8) share a column, which the status line that selects all the columns leaves out.
std::uint8_t Keyboard::encoded_rows() const {
  const auto coded = [this](std::size_t column) {
    std::uint8_t code = 0;
    const std::uint32_t keys = matrix_.line(column);
    if (column == kModifierColumn) {
      code = static_cast<std::uint8_t>(((keys & 1) != 0 ? 7 : 0) | ((keys & 2) != 0 ? 8 : 0));
      return code;
    }
    for (int row = 0; row < 8; ++row) {
      if (((keys >> row) & 1) != 0) {
        code = static_cast<std::uint8_t>(code | (row + 1));
      }
    }
    return code;
  };
  std::uint8_t code = 0;
  if (column_ == kAllColumns) {
    for (std::size_t column = 0; column < kSetHardcopyLamp; ++column) {
      if (column != kModifierColumn) {
        code = static_cast<std::uint8_t>(code | coded(column));
      }
    }
  } else if (column_ < kSetHardcopyLamp) {
    code = coded(column_);
  }
  return static_cast<std::uint8_t>(~code & 0x0F);
}

std::vector<std::string> Keyboard::lit_keys() const {
  std::vector<std::string> out;
  if (shift_lock_lamp_) {
    out.push_back("Key Shift Lock");
  }
  if (hardcopy_lamp_) {
    out.push_back("Key Hardcopy");
  }
  return out;
}

std::map<std::string, std::string> Keyboard::bindings() {
  std::map<std::string, std::string> out;
  for (const KeyboardKind kind : {KeyboardKind::S6009, KeyboardKind::K7669, KeyboardKind::K7652, KeyboardKind::K7659,
                                  KeyboardKind::Membrane, KeyboardKind::Matrix8x8}) {
    for (auto& [control, host] : MatrixKeyboard::bindings(rows_of(kind))) {
      out[control] = std::move(host);
    }
  }
  return out;
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("z1013_keyboard", 1, [&] {
    archive.sync("column", column_);
    archive.sync("shift_lock_lamp", shift_lock_lamp_);
    archive.sync("hardcopy_lamp", hardcopy_lamp_);
  });
}

} // namespace vitrine::cores::z1013
