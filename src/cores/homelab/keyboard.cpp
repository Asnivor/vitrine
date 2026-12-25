// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The contacts are those that each model's ROM decodes. Where MAME's driver has two keys of the HomeLab 4 and the
// BraiLab the other way round, the ROM is followed. Owners built their own cases, so the rows are a typewriter's.

#include "cores/homelab/keyboard.h"

namespace vitrine::cores::homelab {
namespace {

constexpr auto kAccent = MatrixKey::kAccent;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

const std::vector<MatrixRow>& homelab2_rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key 1", "1", "!", "", 2, 1, "1"},
        {"Key 2", "2", "\"", "", 2, 2, "2"},
        {"Key 3", "3", "#", "", 2, 3, "3"},
        {"Key 4", "4", "$", "", 2, 4, "4"},
        {"Key 5", "5", "%", "", 2, 5, "5"},
        {"Key 6", "6", "&", "", 2, 6, "6"},
        {"Key 7", "7", "'", "", 2, 7, "7"},
        {"Key 8", "8", "(", "", 3, 0, "8"},
        {"Key 9", "9", ")", "", 3, 1, "9"},
        {"Key 0", "0", "DEL", "", 2, 0, "0"},
        {"Key =", "=", "-", "", 3, 5, "-"},
        {"Key :", ":", "*", "", 3, 2, "="},
        {"Key ^", "^", "", "", 7, 6, "Page Up"}},
       0.0f},
      {{{"Key Q", "Q", "", "", 6, 1, "Q"},
        {"Key W", "W", "", "", 6, 7, "W"},
        {"Key E", "E", "", "", 4, 5, "E"},
        {"Key R", "R", "", "", 6, 2, "R"},
        {"Key T", "T", "", "", 6, 4, "T"},
        {"Key Y", "Y", "", "", 7, 1, "Y"},
        {"Key U", "U", "", "", 6, 5, "U"},
        {"Key I", "I", "", "", 5, 1, "I"},
        {"Key O", "O", "", "", 5, 7, "O"},
        {"Key P", "P", "", "", 6, 0, "P"},
        {"Key @", "@", "", "", 4, 0, "`"},
        {"Key [", "[", "", "", 7, 3, "["},
        {"Key ]", "]", "", "", 7, 5, "]"}},
       0.5f},
      {{{"Key A", "A", "", "", 4, 1, "A"},
        {"Key S", "S", "", "", 6, 3, "S"},
        {"Key D", "D", "", "", 4, 4, "D"},
        {"Key F", "F", "", "", 4, 6, "F"},
        {"Key G", "G", "", "", 4, 7, "G"},
        {"Key H", "H", "", "", 5, 0, "H"},
        {"Key J", "J", "", "", 5, 2, "J"},
        {"Key K", "K", "", "", 5, 3, "K"},
        {"Key L", "L", "", "", 5, 4, "L"},
        {"Key ;", ";", "+", "", 3, 3, ";"},
        {"Key \\", "\\", "", "", 7, 4, "\\"},
        {"Key Enter", "CR", "", "", 1, 5, "Return", 1.75f, kModifier}},
       0.75f},
      {{{"Key Shift", "SHIFT", "", "", 0, 0, "Left Shift", 1.25f, kShift},
        {"Key Z", "Z", "", "", 7, 2, "Z"},
        {"Key X", "X", "", "", 7, 0, "X"},
        {"Key C", "C", "", "", 4, 3, "C"},
        {"Key V", "V", "", "", 6, 6, "V"},
        {"Key B", "B", "", "", 4, 2, "B"},
        {"Key N", "N", "", "", 5, 6, "N"},
        {"Key M", "M", "", "", 5, 5, "M"},
        {"Key <", "<", ",", "", 3, 4, ","},
        {"Key >", ">", ".", "", 3, 6, "."},
        {"Key ?", "?", "/", "", 3, 7, "/"},
        {"Key _", "_", "", "", 7, 7, "'"},
        {"Key Right Shift", "SHIFT", "", "", 0, 5, "Right Shift", 1.25f, kShift}},
       0.0f},
      {{{kResetKey, "RESET", "", "", -1, 0, "Print Screen", 1.25f, kModifier},
        {"Key Run", "RUN BRK", "", "", 1, 7, "End", 1.25f, kModifier},
        {"Key Tab", "TAB", "", "", 1, 6, "Tab", 1.0f, kModifier},
        {"Key Space", "", "", "", 1, 0, "Space", 6.0f},
        {"Key Left", "←", "", "", 1, 2, "Left, Backspace", 1.0f, kAccent},
        {"Key Up", "↑", "", "", 1, 1, "Up", 1.0f, kAccent},
        {"Key Right", "→", "", "", 1, 3, "Right", 1.0f, kAccent},
        {"Key Home", "HOME", "", "", 1, 4, "Home", 1.0f, kAccent}},
       0.0f},
  };
  return kRows;
}

// Where the later models differ: which contact of lines 0 and 6 each of these keys has.
struct Contact {
  int line;
  int bit;
};
struct Differences {
  Contact down;
  Contact right;
  Contact left;
  Contact semicolon;
};
constexpr Differences kHomelab3{{0, 0}, {0, 2}, {0, 3}, {6, 3}};
constexpr Differences kHomelab4{{0, 0}, {0, 3}, {0, 2}, {6, 3}};
constexpr Differences kBrailab4{{6, 3}, {0, 2}, {0, 3}, {0, 0}};

std::vector<MatrixRow> later_rows(const Differences& at) {
  return {
      {{{"Key 1", "1", "!", "", 4, 1, "1"},
        {"Key 2", "2", "\"", "", 4, 2, "2"},
        {"Key 3", "3", "#", "", 4, 3, "3"},
        {"Key 4", "4", "$", "", 5, 0, "4"},
        {"Key 5", "5", "%", "", 5, 1, "5"},
        {"Key 6", "6", "&", "", 5, 2, "6"},
        {"Key 7", "7", "'", "", 5, 3, "7"},
        {"Key 8", "8", "(", "", 6, 0, "8"},
        {"Key 9", "9", ")", "", 6, 1, "9"},
        {"Key 0", "0", "", "", 4, 0, "0"},
        {"Key =", "=", "-", "", 7, 1, "-"},
        {"Key :", ":", "*", "", 6, 2, "="},
        {"Key ^", "^", "", "", 8, 0, "Page Up"}},
       0.0f},
      {{{"Key Q", "Q", "", "", 13, 1, "Q"},
        {"Key W", "W", "", "", 15, 0, "W"},
        {"Key E", "E", "", "", 9, 2, "E"},
        {"Key R", "R", "", "", 13, 2, "R"},
        {"Key T", "T", "", "", 14, 0, "T"},
        {"Key Y", "Y", "", "", 15, 2, "Y"},
        {"Key U", "U", "", "", 14, 1, "U"},
        {"Key I", "I", "", "", 10, 3, "I"},
        {"Key O", "O", "", "", 12, 1, "O"},
        {"Key P", "P", "", "", 13, 0, "P"},
        {"Key E Acute", "É", "", "", 9, 3, "["},
        {"Key O Acute", "Ó", "", "", 12, 2, "]"}},
       0.5f},
      {{{"Key Alt", "ALT", "", "", 2, 3, "Left Alt", 1.0f, kModifier},
        {"Key A", "A", "", "", 8, 1, "A"},
        {"Key S", "S", "", "", 13, 3, "S"},
        {"Key D", "D", "", "", 9, 1, "D"},
        {"Key F", "F", "", "", 10, 0, "F"},
        {"Key G", "G", "", "", 10, 1, "G"},
        {"Key H", "H", "", "", 10, 2, "H"},
        {"Key J", "J", "", "", 11, 0, "J"},
        {"Key K", "K", "", "", 11, 1, "K"},
        {"Key L", "L", "", "", 11, 2, "L"},
        {"Key ;", ";", "+", "", at.semicolon.line, at.semicolon.bit, ";"},
        {"Key A Acute", "Á", "", "", 8, 2, "'"},
        {"Key Enter", "CR", "", "", 1, 1, "Return", 1.25f, kModifier}},
       0.0f},
      {{{"Key Shift", "SHIFT", "", "", 2, 1, "Left Shift", 1.25f, kShift},
        {"Key Z", "Z", "", "", 15, 3, "Z"},
        {"Key X", "X", "", "", 15, 1, "X"},
        {"Key C", "C", "", "", 9, 0, "C"},
        {"Key V", "V", "", "", 14, 3, "V"},
        {"Key B", "B", "", "", 8, 3, "B"},
        {"Key N", "N", "", "", 12, 0, "N"},
        {"Key M", "M", "", "", 11, 3, "M"},
        {"Key ,", ",", "<", "", 7, 0, ","},
        {"Key .", ".", ">", "", 7, 2, "."},
        {"Key ?", "?", "/", "", 7, 3, "/"},
        {"Key O Diaeresis", "Ö", "", "", 12, 3, "\\"},
        {"Key Right Shift", "SHIFT", "", "", 2, 2, "Right Shift", 1.25f, kShift}},
       0.0f},
      {{{"Key F1", "F1", "", "", 3, 2, "Insert", 1.0f, kModifier},
        {"Key F2", "F2", "", "", 3, 1, "Delete", 1.0f, kModifier},
        {"Key U Diaeresis", "Ü", "", "", 14, 2, "`"},
        {"Key Space", "", "", "", 1, 0, "Space", 6.0f},
        {"Key Left", "←", "", "", at.left.line, at.left.bit, "Left, Backspace", 1.0f, kAccent},
        {"Key Up", "↑", "", "", 0, 1, "Up", 1.0f, kAccent},
        {"Key Down", "↓", "", "", at.down.line, at.down.bit, "Down", 1.0f, kAccent},
        {"Key Right", "→", "", "", at.right.line, at.right.bit, "Right", 1.0f, kAccent}},
       0.5f},
  };
}

} // namespace

const std::vector<MatrixRow>& keyboard_rows(std::string_view model) {
  static const std::vector<MatrixRow> kHomelab3Rows = later_rows(kHomelab3);
  static const std::vector<MatrixRow> kHomelab4Rows = later_rows(kHomelab4);
  static const std::vector<MatrixRow> kBrailab4Rows = later_rows(kBrailab4);
  if (model == "homelab2") {
    return homelab2_rows();
  }
  if (model == "homelab3") {
    return kHomelab3Rows;
  }
  return model == "brailab4" ? kBrailab4Rows : kHomelab4Rows;
}

std::map<std::string, std::string> keyboard_bindings() {
  auto all = MatrixKeyboard::bindings(homelab2_rows());
  all.merge(MatrixKeyboard::bindings(keyboard_rows("homelab4")));
  return all;
}

} // namespace vitrine::cores::homelab
