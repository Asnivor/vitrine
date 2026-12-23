// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The contacts are documented by GPMD85Emulator (SystemPIO.cpp, MIT, Copyright (c) Roman Bórik and Martin Bórik) and
// MAME's driver (src/mame/tesla/pmd85.cpp, BSD-3-Clause, Krzysztof Strzecha). The PMD 85's and the Alfa's rows and
// legends are the machines', from photographs; no photograph of a MAŤO was found, and its rows are its columns' order.

#include "cores/pmd85/keyboard.h"

namespace vitrine::cores::pmd85 {
namespace {

constexpr int kNoLine = -1;
constexpr int kColumns = 16;
constexpr int kMatoColumns = 7;

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;

MatrixKey gap(float width) { return {"", "", "", "", kNoLine, 0, "", width}; }

// The PMD 85: function and editing keys in blue, and red ones round the letters.
const std::vector<MatrixRow>& pmd85_rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key K0", "K0", "", "", 0, 0, "Keypad 0", 1.0f, kAccent},
        {"Key K1", "K1", "", "", 1, 0, "Keypad 1", 1.0f, kAccent},
        {"Key K2", "K2", "", "", 2, 0, "Keypad 2", 1.0f, kAccent},
        {"Key K3", "K3", "", "", 3, 0, "Keypad 3", 1.0f, kAccent},
        {"Key K4", "K4", "", "", 4, 0, "Keypad 4", 1.0f, kAccent},
        {"Key K5", "K5", "", "", 5, 0, "Keypad 5", 1.0f, kAccent},
        {"Key K6", "K6", "", "", 6, 0, "Keypad 6", 1.0f, kAccent},
        {"Key K7", "K7", "", "", 7, 0, "Keypad 7", 1.0f, kAccent},
        {"Key K8", "K8", "", "", 8, 0, "Keypad 8", 1.0f, kAccent},
        {"Key K9", "K9", "", "", 9, 0, "Keypad 9", 1.0f, kAccent},
        {"Key K10", "K10", "", "", 10, 0, "Keypad .", 1.0f, kAccent},
        {"Key K11", "K11", "", "", 11, 0, "Keypad +", 1.0f, kAccent},
        {"Key WRK", "WRK", "", "", 12, 0, "PageUp", 1.0f, kAccent},
        {"Key C-D", "C-D", "", "", 13, 0, "Tab", 1.0f, kAccent},
        {"Key RCL", "RCL", "", "", 14, 0, "PageDown", 1.0f, kAccent},
        {"Key RST", "RST", "", "", kNoLine, 0, "Keypad *", 1.0f, kModifier}},
       0.0f},
      {{{"Key 1", "1", "!", "", 0, 1, "1"},
        {"Key 2", "2", "\"", "", 1, 1, "2"},
        {"Key 3", "3", "#", "", 2, 1, "3"},
        {"Key 4", "4", "$", "", 3, 1, "4"},
        {"Key 5", "5", "%", "", 4, 1, "5"},
        {"Key 6", "6", "&", "", 5, 1, "6"},
        {"Key 7", "7", "'", "", 6, 1, "7"},
        {"Key 8", "8", "(", "", 7, 1, "8"},
        {"Key 9", "9", ")", "", 8, 1, "9"},
        {"Key 0", "0", "-", "", 9, 1, "0"},
        {"Key _", "_", "=", "", 10, 1, "-"},
        {"Key {", "{", "}", "", 11, 1, "="},
        {"Key INS", "INS", "PTL", "", 12, 1, "Insert", 1.0f, kAccent},
        {"Key DEL", "DEL", "", "", 13, 1, "Delete", 1.0f, kAccent},
        {"Key CLR", "CLR", "", "", 14, 1, "Keypad /", 1.0f, kAccent}},
       0.0f},
      {{{"Key Q", "Q", "", "", 0, 2, "Q"},
        {"Key W", "W", "", "", 1, 2, "W"},
        {"Key E", "E", "", "", 2, 2, "E"},
        {"Key R", "R", "", "", 3, 2, "R"},
        {"Key T", "T", "", "", 4, 2, "T"},
        {"Key Z", "Z", "", "", 5, 2, "Z"},
        {"Key U", "U", "", "", 6, 2, "U"},
        {"Key I", "I", "", "", 7, 2, "I"},
        {"Key O", "O", "", "", 8, 2, "O"},
        {"Key P", "P", "", "", 9, 2, "P"},
        {"Key @", "@", "`", "", 10, 2, "["},
        {"Key \\", "\\", "^", "", 11, 2, "\\"},
        {"Key Left", "←", "", "", 12, 2, "Left, Backspace", 1.0f, kAccent},
        {"Key Home", "↖", "", "", 13, 2, "Home", 1.0f, kAccent},
        {"Key Right", "→", "", "", 14, 2, "Right", 1.0f, kAccent}},
       0.4f},
      {{{"Key A", "A", "", "", 0, 3, "A"},
        {"Key S", "S", "", "", 1, 3, "S"},
        {"Key D", "D", "", "", 2, 3, "D"},
        {"Key F", "F", "", "", 3, 3, "F"},
        {"Key G", "G", "", "", 4, 3, "G"},
        {"Key H", "H", "", "", 5, 3, "H"},
        {"Key J", "J", "", "", 6, 3, "J"},
        {"Key K", "K", "", "", 7, 3, "K"},
        {"Key L", "L", "", "", 8, 3, "L"},
        {"Key ;", ";", "+", "", 9, 3, ";"},
        {"Key :", ":", "*", "", 10, 3, "'"},
        {"Key [", "[", "]", "", 11, 3, "]"},
        {"Key Line Start", "|←", "", "", 12, 3, "Up", 1.0f, kAccent},
        {"Key End", "END", "", "", 13, 3, "End", 1.0f, kAccent},
        {"Key Line End", "→|", "", "", 14, 3, "Down", 1.0f, kAccent}},
       0.8f},
      {{{"Key Shift", "↑", "", "", kNoLine, 0, "Left Shift", 1.0f, MatrixKey::kShift},
        {"Key Y", "Y", "", "", 1, 4, "Y"},
        {"Key X", "X", "", "", 2, 4, "X"},
        {"Key C", "C", "", "", 3, 4, "C"},
        {"Key V", "V", "", "", 4, 4, "V"},
        {"Key B", "B", "", "", 5, 4, "B"},
        {"Key N", "N", "", "", 6, 4, "N"},
        {"Key M", "M", "", "", 7, 4, "M"},
        {"Key ,", ",", "<", "", 8, 4, ","},
        {"Key .", ".", ">", "", 9, 4, "."},
        {"Key /", "/", "?", "", 10, 4, "/"},
        {"Key Right Shift", "↑", "", "", kNoLine, 0, "Right Shift", 1.0f, MatrixKey::kShift},
        {"Key STOP", "STOP", "", "", kNoLine, 0, "Escape", 1.0f, kModifier},
        {"Key Left EOL", "EOL", "", "", 13, 4, "Keypad Enter", 1.0f, kModifier},
        {"Key Enter", "EOL", "", "", 14, 4, "Return", 1.0f, kModifier}},
       1.2f},
      {{gap(6.8f),
        {"Key Space", "", "", "", 0, 4, "Space", 4.0f}},
       0.0f},
  };
  return kRows;
}

// The PMD 85-3's matrix has a Caps Lock besides; where its key was is a guess.
const std::vector<MatrixRow>& pmd853_rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key K0", "K0", "", "", 0, 0, "Keypad 0", 1.0f, kAccent},
        {"Key K1", "K1", "", "", 1, 0, "Keypad 1", 1.0f, kAccent},
        {"Key K2", "K2", "", "", 2, 0, "Keypad 2", 1.0f, kAccent},
        {"Key K3", "K3", "", "", 3, 0, "Keypad 3", 1.0f, kAccent},
        {"Key K4", "K4", "", "", 4, 0, "Keypad 4", 1.0f, kAccent},
        {"Key K5", "K5", "", "", 5, 0, "Keypad 5", 1.0f, kAccent},
        {"Key K6", "K6", "", "", 6, 0, "Keypad 6", 1.0f, kAccent},
        {"Key K7", "K7", "", "", 7, 0, "Keypad 7", 1.0f, kAccent},
        {"Key K8", "K8", "", "", 8, 0, "Keypad 8", 1.0f, kAccent},
        {"Key K9", "K9", "", "", 9, 0, "Keypad 9", 1.0f, kAccent},
        {"Key K10", "K10", "", "", 10, 0, "Keypad .", 1.0f, kAccent},
        {"Key K11", "K11", "", "", 11, 0, "Keypad +", 1.0f, kAccent},
        {"Key WRK", "WRK", "", "", 12, 0, "PageUp", 1.0f, kAccent},
        {"Key C-D", "C-D", "", "", 13, 0, "Tab", 1.0f, kAccent},
        {"Key RCL", "RCL", "", "", 14, 0, "PageDown", 1.0f, kAccent},
        {"Key RST", "RST", "", "", kNoLine, 0, "Keypad *", 1.0f, kModifier}},
       0.0f},
      {{{"Key 1", "1", "!", "", 0, 1, "1"},
        {"Key 2", "2", "\"", "", 1, 1, "2"},
        {"Key 3", "3", "#", "", 2, 1, "3"},
        {"Key 4", "4", "$", "", 3, 1, "4"},
        {"Key 5", "5", "%", "", 4, 1, "5"},
        {"Key 6", "6", "&", "", 5, 1, "6"},
        {"Key 7", "7", "'", "", 6, 1, "7"},
        {"Key 8", "8", "(", "", 7, 1, "8"},
        {"Key 9", "9", ")", "", 8, 1, "9"},
        {"Key 0", "0", "-", "", 9, 1, "0"},
        {"Key _", "_", "=", "", 10, 1, "-"},
        {"Key {", "{", "}", "", 11, 1, "="},
        {"Key INS", "INS", "PTL", "", 12, 1, "Insert", 1.0f, kAccent},
        {"Key DEL", "DEL", "", "", 13, 1, "Delete", 1.0f, kAccent},
        {"Key CLR", "CLR", "", "", 14, 1, "Keypad /", 1.0f, kAccent}},
       0.0f},
      {{{"Key Q", "Q", "", "", 0, 2, "Q"},
        {"Key W", "W", "", "", 1, 2, "W"},
        {"Key E", "E", "", "", 2, 2, "E"},
        {"Key R", "R", "", "", 3, 2, "R"},
        {"Key T", "T", "", "", 4, 2, "T"},
        {"Key Z", "Z", "", "", 5, 2, "Z"},
        {"Key U", "U", "", "", 6, 2, "U"},
        {"Key I", "I", "", "", 7, 2, "I"},
        {"Key O", "O", "", "", 8, 2, "O"},
        {"Key P", "P", "", "", 9, 2, "P"},
        {"Key @", "@", "`", "", 10, 2, "["},
        {"Key \\", "\\", "^", "", 11, 2, "\\"},
        {"Key Left", "←", "", "", 12, 2, "Left, Backspace", 1.0f, kAccent},
        {"Key Home", "↖", "", "", 13, 2, "Home", 1.0f, kAccent},
        {"Key Right", "→", "", "", 14, 2, "Right", 1.0f, kAccent}},
       0.4f},
      {{{"Key A", "A", "", "", 0, 3, "A"},
        {"Key S", "S", "", "", 1, 3, "S"},
        {"Key D", "D", "", "", 2, 3, "D"},
        {"Key F", "F", "", "", 3, 3, "F"},
        {"Key G", "G", "", "", 4, 3, "G"},
        {"Key H", "H", "", "", 5, 3, "H"},
        {"Key J", "J", "", "", 6, 3, "J"},
        {"Key K", "K", "", "", 7, 3, "K"},
        {"Key L", "L", "", "", 8, 3, "L"},
        {"Key ;", ";", "+", "", 9, 3, ";"},
        {"Key :", ":", "*", "", 10, 3, "'"},
        {"Key [", "[", "]", "", 11, 3, "]"},
        {"Key Line Start", "|←", "", "", 12, 3, "Up", 1.0f, kAccent},
        {"Key End", "END", "", "", 13, 3, "End", 1.0f, kAccent},
        {"Key Line End", "→|", "", "", 14, 3, "Down", 1.0f, kAccent}},
       0.8f},
      {{{"Key Caps Lock", "C-L", "", "", 12, 4, "CapsLock", 1.0f, kModifier},
        {"Key Shift", "↑", "", "", kNoLine, 0, "Left Shift", 1.0f, MatrixKey::kShift},
        {"Key Y", "Y", "", "", 1, 4, "Y"},
        {"Key X", "X", "", "", 2, 4, "X"},
        {"Key C", "C", "", "", 3, 4, "C"},
        {"Key V", "V", "", "", 4, 4, "V"},
        {"Key B", "B", "", "", 5, 4, "B"},
        {"Key N", "N", "", "", 6, 4, "N"},
        {"Key M", "M", "", "", 7, 4, "M"},
        {"Key ,", ",", "<", "", 8, 4, ","},
        {"Key .", ".", ">", "", 9, 4, "."},
        {"Key /", "/", "?", "", 10, 4, "/"},
        {"Key Right Shift", "↑", "", "", kNoLine, 0, "Right Shift", 1.0f, MatrixKey::kShift},
        {"Key STOP", "STOP", "", "", kNoLine, 0, "Escape", 1.0f, kModifier},
        {"Key Left EOL", "EOL", "", "", 13, 4, "Keypad Enter", 1.0f, kModifier},
        {"Key Enter", "EOL", "", "", 14, 4, "Return", 1.0f, kModifier}},
       0.2f},
      {{gap(6.8f),
        {"Key Space", "", "", "", 0, 4, "Space", 4.0f}},
       0.0f},
  };
  return kRows;
}

// The Didaktik Alfa: black keys in two groups. Four of the right one (GC and three for the picture) aren't known.
const std::vector<MatrixRow>& alfa_rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key K0", "0", "", "", 0, 0, "Keypad 0", 1.0f, kAccent},
        {"Key K1", "1", "", "", 1, 0, "Keypad 1", 1.0f, kAccent},
        {"Key K2", "2", "", "", 2, 0, "Keypad 2", 1.0f, kAccent},
        {"Key K3", "3", "", "", 3, 0, "Keypad 3", 1.0f, kAccent},
        {"Key K4", "4", "", "", 4, 0, "Keypad 4", 1.0f, kAccent},
        {"Key K5", "5", "", "", 5, 0, "Keypad 5", 1.0f, kAccent},
        {"Key K6", "6", "", "", 6, 0, "Keypad 6", 1.0f, kAccent},
        {"Key K7", "7", "", "", 7, 0, "Keypad 7", 1.0f, kAccent},
        {"Key K8", "8", "", "", 8, 0, "Keypad 8", 1.0f, kAccent},
        {"Key K9", "9", "", "", 9, 0, "Keypad 9", 1.0f, kAccent},
        {"Key K10", "10", "", "", 10, 0, "Keypad .", 1.0f, kAccent},
        {"Key K11", "11", "", "", 11, 0, "Keypad +", 1.0f, kAccent},
        gap(1.6f),
        {"Key WRK", "○", "", "", 12, 0, "PageUp", 1.0f, kAccent},
        {"Key C-D", "MSG", "", "", 13, 0, "Tab", 1.0f, kAccent},
        {"Key RCL", "RCL", "", "", 14, 0, "PageDown", 1.0f, kAccent},
        {"Key RST", "RESET", "", "", kNoLine, 0, "Keypad *", 1.0f, kModifier}},
       1.0f},
      {{{"Key 1", "1", "!", "", 0, 1, "1"},
        {"Key 2", "2", "\"", "", 1, 1, "2"},
        {"Key 3", "3", "#", "", 2, 1, "3"},
        {"Key 4", "4", "$", "", 3, 1, "4"},
        {"Key 5", "5", "%", "", 4, 1, "5"},
        {"Key 6", "6", "&", "", 5, 1, "6"},
        {"Key 7", "7", "'", "", 6, 1, "7"},
        {"Key 8", "8", "(", "", 7, 1, "8"},
        {"Key 9", "9", ")", "", 8, 1, "9"},
        {"Key 0", "0", "-", "", 9, 1, "0"},
        {"Key _", "_", "=", "", 10, 1, "-"},
        {"Key STOP", "STOP", "", "", kNoLine, 0, "Escape", 1.0f, kModifier},
        gap(1.1f),
        {"Key INS", "INS", "PAL", "", 12, 1, "Insert", 1.0f, kAccent},
        {"Key DEL", "DEL", "", "", 13, 1, "Delete", 1.0f, kAccent},
        {"Key CLR", "CLR", "", "", 14, 1, "Keypad /", 1.0f, kAccent}},
       1.5f},
      {{{"Key Q", "Q", "", "", 0, 2, "Q"},
        {"Key W", "W", "", "", 1, 2, "W"},
        {"Key E", "E", "", "", 2, 2, "E"},
        {"Key R", "R", "", "", 3, 2, "R"},
        {"Key T", "T", "", "", 4, 2, "T"},
        {"Key Z", "Z", "", "", 5, 2, "Z"},
        {"Key U", "U", "", "", 6, 2, "U"},
        {"Key I", "I", "", "", 7, 2, "I"},
        {"Key O", "O", "", "", 8, 2, "O"},
        {"Key P", "P", "", "", 9, 2, "P"},
        {"Key @", "@", "", "", 10, 2, "["},
        {"Key \\", "\\", "^", "", 11, 2, "\\"},
        gap(2.1f),
        {"Key Left", "←", "", "", 12, 2, "Left, Backspace", 1.0f, kAccent},
        {"Key Home", "HOME", "", "", 13, 2, "Home", 1.0f, kAccent},
        {"Key Right", "→", "", "", 14, 2, "Right", 1.0f, kAccent}},
       0.5f},
      {{{"Key A", "A", "", "", 0, 3, "A"},
        {"Key S", "S", "", "", 1, 3, "S"},
        {"Key D", "D", "", "", 2, 3, "D"},
        {"Key F", "F", "", "", 3, 3, "F"},
        {"Key G", "G", "", "", 4, 3, "G"},
        {"Key H", "H", "", "", 5, 3, "H"},
        {"Key J", "J", "", "", 6, 3, "J"},
        {"Key K", "K", "", "", 7, 3, "K"},
        {"Key L", "L", "", "", 8, 3, "L"},
        {"Key ;", ";", "+", "", 9, 3, ";"},
        {"Key :", ":", "*", "", 10, 3, "'"},
        {"Key [", "(", ")", "", 11, 3, "]"},
        gap(1.8f),
        {"Key Line Start", "|←", "", "", 12, 3, "Up", 1.0f, kAccent},
        {"Key End", "END", "", "", 13, 3, "End", 1.0f, kAccent},
        {"Key Line End", "→|", "", "", 14, 3, "Down", 1.0f, kAccent}},
       0.8f},
      {{{"Key Shift", "↑", "", "", kNoLine, 0, "Left Shift", 1.0f, MatrixKey::kShift},
        {"Key Y", "Y", "", "", 1, 4, "Y"},
        {"Key X", "X", "", "", 2, 4, "X"},
        {"Key C", "C", "", "", 3, 4, "C"},
        {"Key V", "V", "", "", 4, 4, "V"},
        {"Key B", "B", "", "", 5, 4, "B"},
        {"Key N", "N", "", "", 6, 4, "N"},
        {"Key M", "M", "", "", 7, 4, "M"},
        {"Key ,", ",", "<", "", 8, 4, ","},
        {"Key .", ".", ">", "", 9, 4, "."},
        {"Key /", "/", "?", "", 10, 4, "/"},
        {"Key Right Shift", "", "", "", kNoLine, 0, "Right Shift", 1.0f, MatrixKey::kShift},
        gap(2.3f),
        {"Key Left EOL", "", "", "", 13, 4, "Keypad Enter", 1.0f, kModifier},
        {"Key Enter", "END OF LINE", "", "", 14, 4, "Return", 2.0f, kModifier}},
       0.3f},
      {{gap(6.0f),
        {"Key Space", "", "", "", 0, 4, "Space", 2.0f}},
       0.0f},
  };
  return kRows;
}

const std::vector<MatrixRow>& mato_rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key 1", "1", "!", "", 0, 0, "1"},
        {"Key 2", "2", "\"", "", 0, 1, "2"},
        {"Key 3", "3", "#", "", 0, 2, "3"},
        {"Key 4", "4", "$", "", 0, 3, "4"},
        {"Key 5", "5", "%", "", 0, 4, "5"},
        {"Key 6", "6", "&", "", 0, 5, "6"},
        {"Key 7", "7", "'", "", 0, 6, "7"},
        {"Key 8", "8", "(", "", 4, 3, "8"},
        {"Key 9", "9", ")", "", 5, 3, "9"},
        {"Key 0", "0", "-", "", 4, 1, "0"},
        {"Key _", "_", "=", "", 4, 0, "-"},
        {"Key STOP", "STOP", "", "", kNoLine, 0, "Escape", 1.0f, kModifier}},
       0.0f},
      {{{"Key Q", "Q", "", "", 1, 0, "Q"},
        {"Key W", "W", "", "", 1, 1, "W"},
        {"Key E", "E", "", "", 1, 2, "E"},
        {"Key R", "R", "", "", 1, 3, "R"},
        {"Key T", "T", "", "", 1, 4, "T"},
        {"Key Z", "Z", "", "", 1, 5, "Z"},
        {"Key U", "U", "", "", 1, 6, "U"},
        {"Key I", "I", "", "", 4, 6, "I"},
        {"Key O", "O", "", "", 5, 6, "O"},
        {"Key P", "P", "", "", 5, 0, "P"},
        {"Key @", "@", "`", "", 6, 3, "["},
        {"Key \\", "\\", "^", "", 4, 2, "\\"}},
       0.4f},
      {{{"Key A", "A", "", "", 2, 0, "A"},
        {"Key S", "S", "", "", 2, 1, "S"},
        {"Key D", "D", "", "", 2, 2, "D"},
        {"Key F", "F", "", "", 2, 3, "F"},
        {"Key G", "G", "", "", 2, 4, "G"},
        {"Key H", "H", "", "", 2, 5, "H"},
        {"Key J", "J", "", "", 2, 6, "J"},
        {"Key K", "K", "", "", 4, 5, "K"},
        {"Key L", "L", "", "", 5, 5, "L"},
        {"Key ;", ";", "+", "", 5, 2, ";"},
        {"Key :", ":", "*", "", 6, 6, "'"},
        {"Key Enter", "EOL", "", "", kNoLine, 0, "Return, Keypad Enter", 1.0f, kModifier}},
       0.7f},
      {{{"Key Shift", "SHF", "", "", kNoLine, 0, "Left Shift, Right Shift", 1.0f, MatrixKey::kShift},
        {"Key Y", "Y", "", "", 3, 0, "Y"},
        {"Key X", "X", "", "", 3, 1, "X"},
        {"Key C", "C", "", "", 3, 2, "C"},
        {"Key V", "V", "", "", 3, 3, "V"},
        {"Key B", "B", "", "", 3, 4, "B"},
        {"Key N", "N", "", "", 3, 5, "N"},
        {"Key M", "M", "", "", 3, 6, "M"},
        {"Key ,", ",", "<", "", 4, 4, ","},
        {"Key .", ".", ">", "", 5, 4, "."},
        {"Key /", "/", "?", "", 5, 1, "/"}},
       0.0f},
      {{{"Key CNT", "CNT", "", "", kNoLine, 0, "Left Ctrl, Right Ctrl", 1.0f, MatrixKey::kShift},
        gap(1.0f),
        {"Key Space", "", "", "", 6, 2, "Space", 5.0f},
        {"Key Left", "←", "", "", 6, 4, "Left, Backspace", 1.0f, kModifier},
        {"Key Right", "→", "", "", 6, 5, "Right", 1.0f, kModifier},
        {"Key Up", "↑", "", "", 6, 1, "Up", 1.0f, kModifier},
        {"Key Down", "↓", "", "", 6, 0, "Down", 1.0f, kModifier}},
       0.0f},
  };
  return kRows;
}

const std::vector<MatrixRow>& rows_of(KeyboardLayout layout) {
  switch (layout) {
  case KeyboardLayout::kPmd853:
    return pmd853_rows();
  case KeyboardLayout::kAlfa:
    return alfa_rows();
  case KeyboardLayout::kMato:
    return mato_rows();
  case KeyboardLayout::kPmd85:
    break;
  }
  return pmd85_rows();
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller, KeyboardLayout layout)
    : matrix_(controller, rows_of(layout)), shift_(matrix_.key_index("Key Shift")),
      stop_(matrix_.key_index("Key STOP")) {
  if (layout == KeyboardLayout::kMato) {
    control_ = matrix_.key_index("Key CNT");
    end_of_line_ = matrix_.key_index("Key Enter");
  } else {
    right_shift_ = matrix_.key_index("Key Right Shift");
    reset_ = matrix_.key_index("Key RST");
  }
}

std::uint8_t Keyboard::column(int index) const {
  const std::uint32_t closed = matrix_.line(static_cast<std::size_t>(index % kColumns)) & 0x1Fu;
  const std::uint32_t own = (down(shift_) || down(right_shift_) ? 0x20u : 0u) | (down(stop_) ? 0x40u : 0u);
  return static_cast<std::uint8_t>(~(closed | own) & 0xFFu);
}

std::uint8_t Keyboard::mato_columns(std::uint8_t driven) const {
  std::uint32_t closed = down(end_of_line_) ? 0x80u : 0u; // wired past the columns
  for (int column = 0; column < kMatoColumns; ++column) {
    if (((driven >> column) & 1) == 0) {
      closed |= matrix_.line(static_cast<std::size_t>(column));
    }
  }
  return static_cast<std::uint8_t>(~closed & 0xFFu);
}

std::uint8_t Keyboard::mato_modifiers() const {
  const int closed = (down(stop_) ? 0x10 : 0) | (down(shift_) ? 0x20 : 0) | (down(control_) ? 0x40 : 0);
  return static_cast<std::uint8_t>(~closed & 0x70);
}

std::map<std::string, std::string> Keyboard::bindings() {
  auto all = MatrixKeyboard::bindings(pmd853_rows());
  all.merge(MatrixKeyboard::bindings(alfa_rows()));
  all.merge(MatrixKeyboard::bindings(mato_rows()));
  return all;
}

} // namespace vitrine::cores::pmd85
