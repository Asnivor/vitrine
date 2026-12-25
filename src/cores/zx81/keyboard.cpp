// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/zx81/keyboard.h"

#include <span>
#include <string>
#include <utility>

namespace vitrine::cores::zx81 {
namespace {

struct Cap {
  const char* control;
  const char* main;
  const char* keyword = "";  // the word it gives at the start of a line
  const char* shifted = "";  // what SHIFT gives
  const char* function = ""; // after FUNCTION
  float width = 1.0f;
};

// Checked against the ROM's tables at &007E, &00A5, &00CC and &0111.
constexpr Cap kSinclair[4][10] = {
    {{"Key 1", "1", "", "EDIT"},
     {"Key 2", "2", "", "AND"},
     {"Key 3", "3", "", "THEN"},
     {"Key 4", "4", "", "TO"},
     {"Key 5", "5", "", "LEFT"},
     {"Key 6", "6", "", "DOWN"},
     {"Key 7", "7", "", "UP"},
     {"Key 8", "8", "", "RIGHT"},
     {"Key 9", "9", "", "GRAPHICS"},
     {"Key 0", "0", "", "RUBOUT"}},
    {{"Key Q", "Q", "PLOT", "\"\"", "SIN"},
     {"Key W", "W", "UNPLOT", "OR", "COS"},
     {"Key E", "E", "REM", "STEP", "TAN"},
     {"Key R", "R", "RUN", "<=", "INT"},
     {"Key T", "T", "RAND", "<>", "RND"},
     {"Key Y", "Y", "RETURN", ">=", "STR$"},
     {"Key U", "U", "IF", "$", "CHR$"},
     {"Key I", "I", "INPUT", "(", "CODE"},
     {"Key O", "O", "POKE", ")", "PEEK"},
     {"Key P", "P", "PRINT", "\"", "TAB"}},
    {{"Key A", "A", "NEW", "STOP", "ARCSIN"},
     {"Key S", "S", "SAVE", "LPRINT", "ARCCOS"},
     {"Key D", "D", "DIM", "SLOW", "ARCTAN"},
     {"Key F", "F", "FOR", "FAST", "SGN"},
     {"Key G", "G", "GOTO", "LLIST", "ABS"},
     {"Key H", "H", "GOSUB", "**", "SQR"},
     {"Key J", "J", "LOAD", "-", "VAL"},
     {"Key K", "K", "LIST", "+", "LEN"},
     {"Key L", "L", "LET", "=", "USR"},
     {"Key NewLine", "NEW LINE", "", "FUNCTION"}},
    {{"Key Shift", "SHIFT"},
     {"Key Z", "Z", "COPY", ":", "LN"},
     {"Key X", "X", "CLEAR", ";", "EXP"},
     {"Key C", "C", "CONT", "?", "AT"},
     {"Key V", "V", "CLS", "/"},
     {"Key B", "B", "SCROLL", "*", "INKEY$"},
     {"Key N", "N", "NEXT", "<", "NOT"},
     {"Key M", "M", "PAUSE", ">", "\xCF\x80"},
     {"Key Period", ".", "", ","},
     {"Key Space", "SPACE", "", "£", "BREAK"}},
};

// From a photograph (Wikimedia Commons, "RINGO R-470.png"), checked against its ROM's tables at the same places.
constexpr Cap kRingoNumbers[] = {
    {"Key 1", "1", "", "EDIT", "", 1.4f},
    {"Key 2", "2", "", "\"\""},
    {"Key 3", "3", "", "LPRINT"},
    {"Key 4", "4", "", "LLIST"},
    {"Key 5", "5"},
    {"Key 6", "6"},
    {"Key 7", "7"},
    {"Key 8", "8"},
    {"Key 9", "9"},
    {"Key 0", "0"},
    {"Key Delete", "DELETE", "", "", "", 2.1f},
    {"Key Right", "\xE2\x86\x92"},
};
constexpr Cap kRingoTop[] = {
    {"Key Function", "FUNCTION", "", "", "", 1.5f},
    {"Key Q", "Q", "COPY", "OR", "SIN"},
    {"Key W", "W", "IF", "THEN", "ARCSIN"},
    {"Key E", "E", "PAUSE", "SLOW", "COS"},
    {"Key R", "R", "RUN", "FAST", "ARCCOS"},
    {"Key T", "T", "REM", "TO", "TAN"},
    {"Key Y", "Y", "PLOT", "<=", "ARCTAN"},
    {"Key U", "U", "UNPLOT", "<>", "USR"},
    {"Key I", "I", "INPUT", ">=", "INKEY$"},
    {"Key O", "O", "RAND", "$", "RND"},
    {"Key P", "P", "PRINT", "\"", "\xCF\x80"},
    {"Key NewLine", "ENTER", "", "", "", 2.0f},
    {"Key Left", "\xE2\x86\x90"},
};
constexpr Cap kRingoMiddle[] = {
    {"", "", "", "", "", 1.75f},
    {"Key A", "A", "LOAD", "AND"},
    {"Key S", "S", "SAVE", "STOP", "STR$"},
    {"Key D", "D", "DIM", "STEP", "CHR$"},
    {"Key F", "F", "FOR", "**", "SQR"},
    {"Key G", "G", "GOTO", "*", "ABS"},
    {"Key H", "H", "GOSUB", "/", "INT"},
    {"Key J", "J", "RETURN", "-", "SGN"},
    {"Key K", "K", "LET", "+", "EXP"},
    {"Key L", "L", "LIST", "=", "LN"},
    {kRingoInverseKey, "INVERSE VIDEO"},
    {"", "", "", "", "", 1.75f},
    {"Key Up", "\xE2\x86\x91"},
};
constexpr Cap kRingoBottom[] = {
    {"Key Shift", "SHIFT", "", "", "", 2.25f}, {"Key Z", "Z", "CLEAR", "?"},
    {"Key X", "X", "CLS", "(", "LEN"},         {"Key C", "C", "CONT", ")", "CODE"},
    {"Key V", "V", "SCROLL", "<", "VAL"},      {"Key B", "B", "POKE", ">", "PEEK"},
    {"Key N", "N", "NEXT", ":", "NOT"},        {"Key M", "M", "NEW", ";", "AT"},
    {"Key Period", ".", "", ",", "TAB"},       {"Key Graphics", "GRAPHICS"},
    {"Key Shift", "SHIFT", "", "", "", 2.25f}, {"Key Down", "\xE2\x86\x93"},
};
constexpr Cap kRingoSpace[] = {
    {"", "", "", "", "", 4.0f}, {"Key Space", "", "BREAK", "", "", 5.5f}, {"", "", "", "", "", 5.0f}};

emu::KeyboardRow row(std::span<const Cap> caps) {
  using Place = emu::KeyLegend::Place;
  emu::KeyboardRow result;
  for (const auto& cap : caps) {
    emu::KeyCap key;
    key.control = cap.control;
    key.label = cap.main;
    key.width = cap.width;
    key.sticky = key.control == "Key Shift";
    const auto print = [&key](Place place, const char* text) {
      if (*text != '\0') {
        key.legends.push_back({place, text});
      }
    };
    print(Place::Main, cap.main);
    print(Place::Top, cap.keyword);
    print(Place::BottomRight, cap.shifted);
    print(Place::Below, cap.function);
    result.keys.push_back(std::move(key));
  }
  return result;
}

} // namespace

std::vector<emu::KeyboardRow> sinclair_keyboard_rows() {
  std::vector<emu::KeyboardRow> rows;
  for (const auto& caps : kSinclair) {
    rows.push_back(row(caps));
  }
  return rows;
}

std::vector<emu::KeyboardRow> ringo_keyboard_rows() {
  return {row(kRingoNumbers), row(kRingoTop), row(kRingoMiddle), row(kRingoBottom), row(kRingoSpace)};
}

} // namespace vitrine::cores::zx81
