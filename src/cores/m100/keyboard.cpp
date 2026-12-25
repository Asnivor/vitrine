// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/m100/keyboard.h"

#include <array>
#include <stdexcept>

namespace vitrine::cores::m100 {
namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

constexpr std::size_t kLines = 9;
constexpr std::size_t kLockLine = 8;

// The locking keys' contacts on the last line.
struct Locks {
  const char* caps;
  std::uint8_t caps_contact;
  const char* num;
  std::uint8_t num_contact;
};
Locks locks_of(Layout layout) {
  switch (layout) {
  case Layout::M10:
    return {"Key Caps Lock", 0x40, "Key Num", 0x20};
  case Layout::Pc8201a:
    return {"Key Caps Lock", 0x10, "", 0};
  case Layout::Pc8201:
    return {"Key Caps Lock", 0x10, "Key Kana", 0x08};
  default:
    return {"Key Caps Lock", 0x20, "Key Num", 0x10};
  }
}

// The Model 100's physical rows. `line` is the strobe (port A of the 8155, and bit 0 of port B for the ninth) and `bit`
// the column.
std::vector<MatrixRow> tandy_rows() {
  return {
      {{{"Key F1", "F1", "", "", 7, 0, "F1", 1.0f, kModifier},
        {"Key F2", "F2", "", "", 7, 1, "F2", 1.0f, kModifier},
        {"Key F3", "F3", "", "", 7, 2, "F3", 1.0f, kModifier},
        {"Key F4", "F4", "", "", 7, 3, "F4", 1.0f, kModifier},
        {"Key F5", "F5", "", "", 7, 4, "F5", 1.0f, kModifier},
        {"Key F6", "F6", "", "", 7, 5, "F6", 1.0f, kModifier},
        {"Key F7", "F7", "", "", 7, 6, "F7", 1.0f, kModifier},
        {"Key F8", "F8", "", "", 7, 7, "F8", 1.0f, kModifier},
        {"Key Paste", "PASTE", "", "", 6, 4, "Insert", 1.0f, kModifier},
        {"Key Label", "LABEL", "", "", 6, 5, "Home", 1.0f, kModifier},
        {"Key Print", "PRINT", "", "", 6, 6, "Page Up", 1.0f, kModifier},
        {"Key Pause", "PAUSE", "BREAK", "", 8, 7, "Page Down", 1.0f, kModifier},
        {"Key Left", "←", "", "", 5, 4, "Left", 0.75f},
        {"Key Right", "→", "", "", 5, 5, "Right", 0.75f},
        {"Key Up", "↑", "", "", 5, 6, "Up", 0.75f},
        {"Key Down", "↓", "", "", 5, 7, "Down", 0.75f}}},
      {{{"Key Esc", "ESC", "", "", 6, 3, "Escape", 1.0f, kModifier},
        {"Key 1", "1", "!", "", 4, 0, "1"},
        {"Key 2", "2", "@", "", 4, 1, "2"},
        {"Key 3", "3", "#", "", 4, 2, "3"},
        {"Key 4", "4", "$", "", 4, 3, "4"},
        {"Key 5", "5", "%", "", 4, 4, "5"},
        {"Key 6", "6", "^", "", 4, 5, "6"},
        {"Key 7", "7", "&", "", 4, 6, "7"},
        {"Key 8", "8", "*", "", 4, 7, "8"},
        {"Key 9", "9", "(", "", 5, 0, "9"},
        {"Key 0", "0", ")", "", 5, 1, "0"},
        {"Key -", "-", "_", "", 5, 2, "-"},
        {"Key =", "=", "+", "", 5, 3, "="},
        {"Key Del", "BKSP", "DEL", "", 6, 1, "Backspace", 1.5f, kModifier}},
       0.25f},
      {{{"Key Tab", "TAB", "", "", 6, 2, "Tab", 1.5f, kModifier},
        {"Key Q", "Q", "", "", 2, 0, "Q"},
        {"Key W", "W", "", "", 2, 1, "W"},
        {"Key E", "E", "", "", 2, 2, "E"},
        {"Key R", "R", "", "", 2, 3, "R"},
        {"Key T", "T", "", "", 2, 4, "T"},
        {"Key Y", "Y", "", "", 2, 5, "Y"},
        {"Key U", "U", "", "4", 2, 6, "U"},
        {"Key I", "I", "", "5", 2, 7, "I"},
        {"Key O", "O", "", "6", 3, 0, "O"},
        {"Key P", "P", "", "", 3, 1, "P"},
        {"Key [", "[", "]", "", 3, 2, "["}},
       0.25f},
      {{{"Key Ctrl", "CTRL", "", "", 8, 1, "Left Ctrl", 1.75f, kShift},
        {"Key A", "A", "", "", 1, 0, "A"},
        {"Key S", "S", "", "", 1, 1, "S"},
        {"Key D", "D", "", "", 1, 2, "D"},
        {"Key F", "F", "", "", 1, 3, "F"},
        {"Key G", "G", "", "", 1, 4, "G"},
        {"Key H", "H", "", "", 1, 5, "H"},
        {"Key J", "J", "", "1", 1, 6, "J"},
        {"Key K", "K", "", "2", 1, 7, "K"},
        {"Key L", "L", "", "3", 0, 7, "L"},
        {"Key ;", ";", ":", "", 3, 3, ";"},
        {"Key '", "'", "\"", "", 3, 4, "'"},
        {"Key Enter", "ENTER", "", "", 6, 7, "Return", 1.75f, kModifier}},
       0.25f},
      {{{"Key Caps Lock", "CAPS LOCK", "", "", -1, 0, "CapsLock", 1.0f, kModifier},
        {"Key Shift", "SHIFT", "", "", 8, 0, "Left Shift, Right Shift", 1.25f, kShift},
        {"Key Z", "Z", "", "", 0, 0, "Z"},
        {"Key X", "X", "", "", 0, 1, "X"},
        {"Key C", "C", "", "", 0, 2, "C"},
        {"Key V", "V", "", "", 0, 3, "V"},
        {"Key B", "B", "", "", 0, 4, "B"},
        {"Key N", "N", "", "", 0, 5, "N"},
        {"Key M", "M", "", "0", 0, 6, "M"},
        {"Key ,", ",", "<", "", 3, 5, ","},
        {"Key .", ".", ">", "", 3, 6, "."},
        {"Key /", "/", "?", "", 3, 7, "/"},
        {"Key Shift", "SHIFT", "", "", 8, 0, "Left Shift, Right Shift", 1.25f, kShift}}},
      {{{"Key Grph", "GRPH", "", "", 8, 2, "Left Alt", 1.0f, kShift},
        {"Key Space", "", "", "", 6, 0, "Space", 7.0f},
        {"Key Code", "CODE", "", "", 8, 3, "Right Alt", 1.0f, kShift},
        {"Key Num", "NUM", "", "", -1, 0, "Right Ctrl", 1.0f, kModifier}},
       2.25f},
  };
}

// The M10's 27 keys that differ from country to country, in the order of the matrix from its first line, as the ROM's
// tables have them (&787F): what each types, and with SHIFT.
struct Legend {
  const char* label;
  const char* shifted;
};
constexpr std::size_t kNationalKeys = 27;
constexpr std::array<std::array<Legend, kNationalKeys>, 4> kNational = {{
    {{{"Q", ""}, {"W", ""}, {"[", "{"}, {"1", "!"}, {"2", "\""}, {"3", "#"}, {"4", "$"}, {"5", "%"}, {"Y", ""},
      {"6", "&"}, {"7", "'"}, {"8", "("}, {"9", ")"}, {"0", "_"}, {"-", "="}, {"^", "~"}, {"]", "}"},
      {"@", "`"}, {";", "+"}, {":", "*"}, {"/", "?"}, {".", ">"}, {",", "<"}, {"M", ""}, {"A", ""},
      {"\\", "|"}, {"Z", ""}}},
    {{{"Q", ""}, {"W", ""}, {"+", "*"}, {"1", "!"}, {"2", "\""}, {"3", "§"}, {"4", "$"}, {"5", "%"}, {"Z", ""},
      {"6", "&"}, {"7", "/"}, {"8", "("}, {"9", ")"}, {"0", "="}, {"ß", "?"}, {"'", "`"}, {"#", "^"},
      {"Ü", ""}, {"Ö", ""}, {"Ä", ""}, {"-", "_"}, {".", ":"}, {",", ";"}, {"M", ""}, {"A", ""}, {"<", ">"},
      {"Y", ""}}},
    {{{"Q", ""}, {"Z", ""}, {"$", "&"}, {"£", "1"}, {"é", "2"}, {"\"", "3"}, {"'", "4"}, {"(", "5"}, {"Y", ""},
      {"_", "6"}, {"è", "7"}, {"^", "8"}, {"ç", "9"}, {"à", "0"}, {")", "°"}, {"-", "+"}, {"*", "§"},
      {"ì", "="}, {"M", ""}, {"ù", "%"}, {"ò", "!"}, {":", "/"}, {";", "."}, {",", "?"}, {"A", ""}, {"<", ">"},
      {"W", ""}}},
    {{{"A", ""}, {"Z", ""}, {"$", "*"}, {"£", "1"}, {"é", "2"}, {"\"", "3"}, {"'", "4"}, {"(", "5"}, {"Y", ""},
      {"-", "6"}, {"è", "7"}, {"_", "8"}, {"ç", "9"}, {"à", "0"}, {")", "°"}, {"=", "+"}, {"`", "&"},
      {"^", "¨"}, {"M", ""}, {"ù", "%"}, {"!", "§"}, {":", "/"}, {";", "."}, {",", "?"}, {"Q", ""}, {"<", ">"},
      {"W", ""}}},
}};

// The M10's rows as its photographs show them.
std::vector<MatrixRow> m10_rows(National national) {
  constexpr int kColumns = 8;
  // One of the 27, named by its QWERTY legend; `pad` is the number it types with NUM down.
  const auto key = [&](const char* control, int line, int bit, const char* host, const char* pad = "") {
    const auto& legend = kNational[static_cast<std::size_t>(national)][static_cast<std::size_t>(line * kColumns + bit)];
    return MatrixKey{control, legend.label, legend.shifted, pad, line, bit, host};
  };
  return {
      {{{"Key F1", "F1", "", "", 7, 0, "F1", 1.0f, kModifier},
        {"Key F2", "F2", "", "", 7, 1, "F2", 1.0f, kModifier},
        {"Key F3", "F3", "", "", 7, 2, "F3", 1.0f, kModifier},
        {"Key F4", "F4", "", "", 7, 3, "F4", 1.0f, kModifier},
        {"Key F5", "F5", "", "", 7, 4, "F5", 1.0f, kModifier},
        {"Key F6", "F6", "", "", 7, 5, "F6", 1.0f, kModifier},
        {"Key F7", "F7", "", "", 7, 6, "F7", 1.0f, kModifier},
        {"Key F8", "F8", "", "", 7, 7, "F8", 1.0f, kModifier},
        {"Key Paste", "PASTE", "", "", 6, 7, "Insert", 1.0f, kModifier},
        {"Key Label", "LABEL", "", "", 8, 0, "Home", 1.0f, kModifier},
        {"Key Print", "PRINT", "", "", 8, 1, "Page Up", 1.0f, kModifier},
        {"Key Pause", "PAUSE", "BREAK", "", 8, 7, "Page Down", 1.0f, kModifier},
        {"Key Left", "←", "", "", 6, 0, "Left", 0.75f},
        {"Key Right", "→", "", "", 6, 1, "Right", 0.75f},
        {"Key Up", "↑", "", "", 6, 2, "Up", 0.75f},
        {"Key Down", "↓", "", "", 6, 3, "Down", 0.75f}}},
      {{key("Key [", 0, 2, "`"),
        key("Key 1", 0, 3, "1"),
        key("Key 2", 0, 4, "2"),
        key("Key 3", 0, 5, "3"),
        key("Key 4", 0, 6, "4"),
        key("Key 5", 0, 7, "5"),
        key("Key 6", 1, 1, "6"),
        key("Key 7", 1, 2, "7", "7"),
        key("Key 8", 1, 3, "8", "8"),
        key("Key 9", 1, 4, "9", "9"),
        key("Key 0", 1, 5, "0"),
        key("Key -", 1, 6, "-"),
        key("Key ^", 1, 7, "="),
        key("Key ]", 2, 0, "]")}},
      {{{"Key Tab", "TAB", "", "", 6, 5, "Tab", 1.5f, kModifier},
        key("Key Q", 0, 0, "Q"),
        key("Key W", 0, 1, "W"),
        {"Key E", "E", "", "", 5, 0, "E"},
        {"Key R", "R", "", "", 5, 1, "R"},
        {"Key T", "T", "", "", 5, 2, "T"},
        key("Key Y", 1, 0, "Y"),
        {"Key U", "U", "", "4", 5, 3, "U"},
        {"Key I", "I", "", "5", 5, 4, "I"},
        {"Key O", "O", "", "6", 5, 5, "O"},
        {"Key P", "P", "", "", 5, 6, "P"},
        key("Key @", 2, 1, "["),
        {"Key Enter", "ENTER", "", "", 6, 6, "Return", 1.75f, kModifier}}},
      {{{"Key Caps Lock", "SHIFT LOCK", "", "", -1, 0, "CapsLock", 1.75f, kModifier},
        key("Key A", 3, 0, "A"),
        {"Key S", "S", "", "", 4, 0, "S"},
        {"Key D", "D", "", "", 4, 1, "D"},
        {"Key F", "F", "", "", 4, 2, "F"},
        {"Key G", "G", "", "", 4, 3, "G"},
        {"Key H", "H", "", "", 4, 4, "H"},
        {"Key J", "J", "", "1", 4, 5, "J"},
        {"Key K", "K", "", "2", 4, 6, "K"},
        {"Key L", "L", "", "3", 4, 7, "L"},
        key("Key ;", 2, 2, ";"),
        key("Key :", 2, 3, "'")}},
      {{{"Key Shift", "SHIFT", "", "", 8, 2, "Left Shift, Right Shift", 1.5f, kShift},
        key("Key \\", 3, 1, "\\"),
        key("Key Z", 3, 2, "Z"),
        {"Key X", "X", "", "", 3, 3, "X"},
        {"Key C", "C", "", "", 3, 4, "C"},
        {"Key V", "V", "", "", 3, 5, "V"},
        {"Key B", "B", "", "", 3, 6, "B"},
        {"Key N", "N", "", "", 3, 7, "N"},
        key("Key M", 2, 7, "M", "0"),
        key("Key ,", 2, 6, ","),
        key("Key .", 2, 5, "."),
        key("Key /", 2, 4, "/"),
        {"Key Shift", "SHIFT", "", "", 8, 2, "", 1.75f, kShift}}},
      {{{"Key Ctrl", "CTRL", "", "", 8, 3, "Left Ctrl", 1.0f, kShift},
        {"Key Grph", "GRPH", "", "", 8, 4, "Left Alt", 1.0f, kShift},
        {"Key Space", "", "", "", 5, 7, "Space", 7.0f},
        {"Key Num", "NUM", "", "", -1, 0, "Right Ctrl", 1.0f, kModifier},
        {"Key Del", "BS", "DEL", "", 6, 4, "Backspace", 1.0f, kModifier}},
       2.0f},
  };
}

// The PC-8201A's, as sold outside Japan, from its photographs.
std::vector<MatrixRow> pc8201a_rows() {
  return {
      {{{"Key Stop", "STOP", "", "", 7, 7, "Page Down", 1.0f, kModifier},
        {"Key F1", "f·1", "", "", 7, 0, "F1", 1.25f, kModifier},
        {"Key F2", "f·2", "", "", 7, 1, "F2", 1.25f, kModifier},
        {"Key F3", "f·3", "", "", 7, 2, "F3", 1.25f, kModifier},
        {"Key F4", "f·4", "", "", 7, 3, "F4", 1.25f, kModifier},
        {"Key F5", "f·5", "", "", 7, 4, "F5", 1.25f, kModifier},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key Paste", "PAST", "INS", "", 5, 7, "Insert", 1.0f, kModifier},
        {"Key Del", "DEL", "BS", "", 6, 0, "Backspace", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key Left", "←", "", "", 6, 3, "Left", 0.75f, kModifier},
        {"Key Up", "↑", "", "", 6, 1, "Up", 0.75f, kModifier},
        {"Key Down", "↓", "", "", 6, 2, "Down", 0.75f, kModifier},
        {"Key Right", "→", "", "", 6, 4, "Right", 0.75f, kModifier}},
       0.5f},
      {{{"Key Esc", "ESC", "", "", 6, 6, "Escape", 1.0f, kModifier},
        {"Key 1", "1", "!", "", 4, 0, "1"},
        {"Key 2", "2", "\"", "", 4, 1, "2"},
        {"Key 3", "3", "#", "", 4, 2, "3"},
        {"Key 4", "4", "$", "", 4, 3, "4"},
        {"Key 5", "5", "%", "", 4, 4, "5"},
        {"Key 6", "6", "&", "", 4, 5, "6"},
        {"Key 7", "7", "'", "", 4, 6, "7"},
        {"Key 8", "8", "(", "", 4, 7, "8"},
        {"Key 9", "9", ")", "", 5, 0, "9"},
        {"Key 0", "0", "_", "", 5, 1, "0"},
        {"Key -", "-", "=", "", 5, 4, "-"}}},
      {{{"Key Tab", "TAB", "", "", 6, 5, "Tab", 1.5f, kModifier},
        {"Key Q", "Q", "", "", 2, 0, "Q"},
        {"Key W", "W", "", "", 2, 1, "W"},
        {"Key E", "E", "", "", 2, 2, "E"},
        {"Key R", "R", "", "", 2, 3, "R"},
        {"Key T", "T", "", "", 2, 4, "T"},
        {"Key Y", "Y", "", "", 2, 5, "Y"},
        {"Key U", "U", "", "", 2, 6, "U"},
        {"Key I", "I", "", "", 2, 7, "I"},
        {"Key O", "O", "", "", 3, 0, "O"},
        {"Key P", "P", "", "", 3, 1, "P"},
        {"Key @", "@", "^", "", 3, 2, "="},
        {"Key \\", "\\", "|", "", 3, 3, "\\"}}},
      {{{"Key Ctrl", "CTRL", "", "", 8, 1, "Left Ctrl", 1.0f, kShift},
        {"Key A", "A", "", "", 1, 0, "A"},
        {"Key S", "S", "", "", 1, 1, "S"},
        {"Key D", "D", "", "", 1, 2, "D"},
        {"Key F", "F", "", "", 1, 3, "F"},
        {"Key G", "G", "", "", 1, 4, "G"},
        {"Key H", "H", "", "", 1, 5, "H"},
        {"Key J", "J", "", "", 1, 6, "J"},
        {"Key K", "K", "", "", 1, 7, "K"},
        {"Key L", "L", "", "", 0, 7, "L"},
        {"Key ;", ";", "+", "", 5, 2, ";"},
        {"Key :", ":", "*", "", 5, 3, "'"},
        {"Key Enter", "RETURN", "", "", 6, 7, "Return", 1.5f, kModifier}},
       0.75f},
      {{{"Key Caps Lock", "CAPS", "", "", -1, 0, "CapsLock", 1.0f, kModifier},
        {"Key Shift", "SHIFT", "", "", 8, 0, "Left Shift, Right Shift", 1.25f, kShift},
        {"Key Z", "Z", "", "", 0, 0, "Z"},
        {"Key X", "X", "", "", 0, 1, "X"},
        {"Key C", "C", "", "", 0, 2, "C"},
        {"Key V", "V", "", "", 0, 3, "V"},
        {"Key B", "B", "", "", 0, 4, "B"},
        {"Key N", "N", "", "", 0, 5, "N"},
        {"Key M", "M", "", "", 0, 6, "M"},
        {"Key ,", ",", "<", "", 3, 4, ","},
        {"Key .", ".", ">", "", 3, 5, "."},
        {"Key /", "/", "?", "", 3, 6, "/"},
        {"Key Shift", "SHIFT", "", "", 8, 0, "", 1.5f, kShift}}},
      {{{"Key Grph", "GRPH", "", "", 8, 2, "Left Alt", 1.0f, kShift},
        {"Key Space", "", "", "", 5, 6, "Space", 7.0f},
        {"Key [", "[", "{", "", 5, 5, "["},
        {"Key ]", "]", "}", "", 3, 7, "]"}},
       2.25f},
  };
}

// The PC-8201's, as sold in Japan, whose kana key locks.
std::vector<MatrixRow> pc8201_rows() {
  return {
      {{{"Key Stop", "STOP", "", "", 7, 7, "Page Down", 1.0f, kModifier},
        {"Key F1", "f·1", "", "", 7, 0, "F1", 1.25f, kModifier},
        {"Key F2", "f·2", "", "", 7, 1, "F2", 1.25f, kModifier},
        {"Key F3", "f·3", "", "", 7, 2, "F3", 1.25f, kModifier},
        {"Key F4", "f·4", "", "", 7, 3, "F4", 1.25f, kModifier},
        {"Key F5", "f·5", "", "", 7, 4, "F5", 1.25f, kModifier},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key Paste", "PAST", "INS", "", 5, 6, "Insert", 1.0f, kModifier},
        {"Key Del", "DEL", "BS", "", 5, 7, "Backspace", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key Left", "←", "", "", 6, 2, "Left", 0.75f, kModifier},
        {"Key Up", "↑", "", "", 6, 0, "Up", 0.75f, kModifier},
        {"Key Down", "↓", "", "", 6, 1, "Down", 0.75f, kModifier},
        {"Key Right", "→", "", "", 6, 3, "Right", 0.75f, kModifier}},
       0.5f},
      {{{"Key Esc", "ESC", "", "", 6, 5, "Escape", 1.0f, kModifier},
        {"Key 1", "1", "!", "", 4, 0, "1"},
        {"Key 2", "2", "\"", "", 4, 1, "2"},
        {"Key 3", "3", "#", "", 4, 2, "3"},
        {"Key 4", "4", "$", "", 4, 3, "4"},
        {"Key 5", "5", "%", "", 4, 4, "5"},
        {"Key 6", "6", "&", "", 4, 5, "6"},
        {"Key 7", "7", "'", "", 4, 6, "7"},
        {"Key 8", "8", "(", "", 4, 7, "8"},
        {"Key 9", "9", ")", "", 5, 0, "9"},
        {"Key 0", "0", "", "", 5, 1, "0"},
        {"Key -", "-", "=", "", 5, 4, "-"}}},
      {{{"Key Tab", "TAB", "", "", 6, 4, "Tab", 1.5f, kModifier},
        {"Key Q", "Q", "", "", 2, 0, "Q"},
        {"Key W", "W", "", "", 2, 1, "W"},
        {"Key E", "E", "", "", 2, 2, "E"},
        {"Key R", "R", "", "", 2, 3, "R"},
        {"Key T", "T", "", "", 2, 4, "T"},
        {"Key Y", "Y", "", "", 2, 5, "Y"},
        {"Key U", "U", "", "", 2, 6, "U"},
        {"Key I", "I", "", "", 2, 7, "I"},
        {"Key O", "O", "", "", 3, 0, "O"},
        {"Key P", "P", "", "", 3, 1, "P"},
        {"Key @", "@", "[", "", 3, 2, "["},
        {"Key Yen", "¥", "]", "", 3, 3, "\\"}}},
      {{{"Key Ctrl", "CTRL", "", "", 8, 1, "Left Ctrl", 1.0f, kShift},
        {"Key A", "A", "", "", 1, 0, "A"},
        {"Key S", "S", "", "", 1, 1, "S"},
        {"Key D", "D", "", "", 1, 2, "D"},
        {"Key F", "F", "", "", 1, 3, "F"},
        {"Key G", "G", "", "", 1, 4, "G"},
        {"Key H", "H", "", "", 1, 5, "H"},
        {"Key J", "J", "", "", 1, 6, "J"},
        {"Key K", "K", "", "", 1, 7, "K"},
        {"Key L", "L", "", "", 0, 7, "L"},
        {"Key ;", ";", "+", "", 5, 2, ";"},
        {"Key :", ":", "*", "", 5, 3, "'"},
        {"Key Enter", "RETURN", "", "", 6, 6, "Return", 1.5f, kModifier}},
       0.75f},
      {{{"Key Caps Lock", "CAPS", "", "", -1, 0, "CapsLock", 1.0f, kModifier},
        {"Key Shift", "SHIFT", "", "", 8, 0, "Left Shift, Right Shift", 1.25f, kShift},
        {"Key Z", "Z", "", "", 0, 0, "Z"},
        {"Key X", "X", "", "", 0, 1, "X"},
        {"Key C", "C", "", "", 0, 2, "C"},
        {"Key V", "V", "", "", 0, 3, "V"},
        {"Key B", "B", "", "", 0, 4, "B"},
        {"Key N", "N", "", "", 0, 5, "N"},
        {"Key M", "M", "", "", 0, 6, "M"},
        {"Key ,", ",", "<", "", 3, 4, ","},
        {"Key .", ".", ">", "", 3, 5, "."},
        {"Key /", "/", "?", "", 3, 6, "/"},
        {"Key Shift", "SHIFT", "", "", 8, 0, "", 1.5f, kShift}}},
      {{{"Key Grph", "GRPH", "", "", 8, 2, "Left Alt", 1.0f, kShift},
        {"Key Space", "", "", "", 5, 5, "Space", 7.0f},
        {"Key Kana", "カナ", "", "", -1, 0, "Right Alt", 1.0f, kModifier},
        {"Key ^", "^", "_", "", 3, 7, "="}},
       2.25f},
  };
}

std::vector<MatrixRow> rows_of(Layout layout, National national) {
  switch (layout) {
  case Layout::M10:
    return m10_rows(national);
  case Layout::Pc8201a:
    return pc8201a_rows();
  case Layout::Pc8201:
    return pc8201_rows();
  default:
    return tandy_rows();
  }
}

} // namespace

National national_of(std::string_view name) {
  constexpr std::array<std::string_view, 4> kNames = {"qwerty", "qwertz", "qzerty", "azerty"};
  for (std::size_t index = 0; index < kNames.size(); ++index) {
    if (kNames[index] == name) {
      return static_cast<National>(index);
    }
  }
  throw std::runtime_error("Olivetti M10: no such keyboard: " + std::string(name));
}

const char* keyboard_style(Layout layout) {
  switch (layout) {
  case Layout::M10:
    return "m10";
  case Layout::Pc8201a:
  case Layout::Pc8201:
    return "pc8201";
  default:
    return "m100";
  }
}

Keyboard::Keyboard(emu::ControllerDefinition& controller, Layout layout, National national)
    : keys_(controller, rows_of(layout, national)) {
  const Locks locks = locks_of(layout);
  caps_.key = keys_.key_index(locks.caps);
  caps_.contact = locks.caps_contact;
  if (locks.num_contact != 0) {
    num_.key = keys_.key_index(locks.num);
    num_.contact = locks.num_contact;
  }
}

void Keyboard::sample(const emu::InputFrame& input) {
  keys_.sample(input);
  for (Lock* lock : {&caps_, &num_}) {
    if (lock->contact == 0) {
      continue;
    }
    const bool held = keys_.pressed(lock->key);
    if (held && !lock->held) {
      lock->down = !lock->down;
    }
    lock->held = held;
  }
}

void Keyboard::release_locks() {
  caps_.down = false;
  num_.down = false;
}

std::uint8_t Keyboard::read(unsigned lines) const {
  std::uint32_t down = 0;
  for (std::size_t line = 0; line < kLines; ++line) {
    if (((lines >> line) & 1) == 0) {
      down |= keys_.line(line);
      if (line == kLockLine) {
        down |= static_cast<std::uint32_t>((caps_.down ? caps_.contact : 0) | (num_.down ? num_.contact : 0));
      }
    }
  }
  return static_cast<std::uint8_t>(~down & 0xFF);
}

std::map<std::string, std::string> Keyboard::bindings() {
  auto all = MatrixKeyboard::bindings(tandy_rows());
  for (const Layout layout : {Layout::M10, Layout::Pc8201a, Layout::Pc8201}) {
    all.merge(MatrixKeyboard::bindings(rows_of(layout, National::Qwerty)));
  }
  return all;
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    archive.sync("caps_held", caps_.held);
    archive.sync("caps_down", caps_.down);
    archive.sync("num_held", num_.held);
    archive.sync("num_down", num_.down);
  });
}

} // namespace vitrine::cores::m100
