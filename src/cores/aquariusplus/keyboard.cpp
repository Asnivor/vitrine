// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) 2024 Frank van den Hoef
// Derived from: aquarius-plus @ d6e72df81b
//               System/emulator/esp32/Keyboard.cpp and FpgaCores/AqKeyboardDefs.h (the matrix and the
//               American layout's characters)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/aquariusplus/keyboard.h"

namespace vitrine::cores::aquariusplus {
namespace {

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;
constexpr int kApart = -1; // not in the matrix

// `number` is the key's place in the matrix, a line for every eight.
MatrixKey key(int number, const char* control, const char* label, const char* shifted, const char* host,
              float width = 1.0f, std::uint8_t look = kPlain) {
  return {control, label, shifted, "", number < 0 ? -1 : number / 8, number < 0 ? 0 : number % 8, host, width, look};
}
MatrixKey gap(float width) {
  MatrixKey space;
  space.width = width;
  return space;
}

constexpr KeyCharacters kCharacters[] = {
    {"Key A", 'a', 'A'},           {"Key B", 'b', 'B'},
    {"Key C", 'c', 'C'},           {"Key D", 'd', 'D'},
    {"Key E", 'e', 'E'},           {"Key F", 'f', 'F'},
    {"Key G", 'g', 'G'},           {"Key H", 'h', 'H'},
    {"Key I", 'i', 'I'},           {"Key J", 'j', 'J'},
    {"Key K", 'k', 'K'},           {"Key L", 'l', 'L'},
    {"Key M", 'm', 'M'},           {"Key N", 'n', 'N'},
    {"Key O", 'o', 'O'},           {"Key P", 'p', 'P'},
    {"Key Q", 'q', 'Q'},           {"Key R", 'r', 'R'},
    {"Key S", 's', 'S'},           {"Key T", 't', 'T'},
    {"Key U", 'u', 'U'},           {"Key V", 'v', 'V'},
    {"Key W", 'w', 'W'},           {"Key X", 'x', 'X'},
    {"Key Y", 'y', 'Y'},           {"Key Z", 'z', 'Z'},
    {"Key 1", '1', '!'},           {"Key 2", '2', '@'},
    {"Key 3", '3', '#'},           {"Key 4", '4', '$'},
    {"Key 5", '5', '%'},           {"Key 6", '6', '^'},
    {"Key 7", '7', '&'},           {"Key 8", '8', '*'},
    {"Key 9", '9', '('},           {"Key 0", '0', ')'},
    {"Key -", '-', '_'},           {"Key =", '=', '+'},
    {"Key [", '[', '{'},           {"Key ]", ']', '}'},
    {"Key \\", '\\', '|'},         {"Key ;", ';', ':'},
    {"Key '", '\'', '"'},          {"Key `", '`', '~'},
    {"Key ,", ',', '<'},           {"Key .", '.', '>'},
    {"Key /", '/', '?'},           {"Key Space", ' ', ' '},
    {"Key Return", '\r', '\r'},    {"Key Esc", 0x03, 0x03},
    {"Key Backspace", 0x08, 0x08}, {"Key Tab", 0x09, 0x8C},
    {"Key F1", 0x80, 0x80},        {"Key F2", 0x81, 0x81},
    {"Key F3", 0x82, 0x82},        {"Key F4", 0x83, 0x83},
    {"Key F5", 0x84, 0x84},        {"Key F6", 0x85, 0x85},
    {"Key F7", 0x86, 0x86},        {"Key F8", 0x87, 0x87},
    {"Key F9", 0x90, 0x90},        {"Key F10", 0x91, 0x91},
    {"Key F11", 0x92, 0x92},       {"Key F12", 0x93, 0x93},
    {"Key Print", 0x88, 0x88},     {"Key Pause", 0x89, 0x89},
    {"Key Insert", 0x9D, 0x9D},    {"Key Home", 0x9B, 0x9B},
    {"Key Page Up", 0x8A, 0x8A},   {"Key Delete", 0x7F, 0x7F},
    {"Key End", 0x9A, 0x9A},       {"Key Page Down", 0x8B, 0x8B},
    {"Key Right", 0x8E, 0x8E},     {"Key Left", 0x9E, 0x9E},
    {"Key Down", 0x9F, 0x9F},      {"Key Up", 0x8F, 0x8F},
    {"Key Keypad /", '/', '/'},    {"Key Keypad *", '*', '*'},
    {"Key Keypad -", '-', '-'},    {"Key Keypad +", '+', '+'},
    {"Key Keypad 0", '0', '0'},    {"Key Keypad 1", '1', '1'},
    {"Key Keypad 2", '2', '2'},    {"Key Keypad 3", '3', '3'},
    {"Key Keypad 4", '4', '4'},    {"Key Keypad 5", '5', '5'},
    {"Key Keypad 6", '6', '6'},    {"Key Keypad 7", '7', '7'},
    {"Key Keypad 8", '8', '8'},    {"Key Keypad 9", '9', '9'},
    {"Key Keypad .", '.', '.'},    {"Key Keypad Enter", '\r', '\r'},
};

// What the right Alt's two characters make together, in either order.
struct Composed {
  std::uint8_t first, second, result;
};
// clang-format off
constexpr Composed kComposed[] = {
    {0xA8, ' ', 0xA8}, {0xB4, ' ', 0xB4}, {'\'', ' ', '\''}, {'"', ' ', '"'}, {'`', ' ', '`'}, {'~', ' ', '~'},
    {'^', ' ', '^'}, {'=', 'C', 0x80}, {'=', 'c', 0x80}, {'=', 'E', 0x80}, {':', ')', 0x81}, {'<', '3', 0x84},
    {' ', ' ', 0xA0}, {'!', '!', 0xA1}, {'|', 'c', 0xA2}, {'/', 'c', 0xA2}, {'-', 'L', 0xA3}, {'o', 'x', 0xA4},
    {'Y', '=', 0xA5}, {'!', '^', 0xA6}, {'o', 's', 0xA7}, {'o', 'c', 0xA9}, {'o', 'C', 0xA9}, {'O', 'c', 0xA9},
    {'O', 'C', 0xA9}, {'a', 'a', 0xAA}, {'<', '<', 0xAB}, {'-', ',', 0xAC}, {'-', '-', 0xAD}, {'o', 'r', 0xAE},
    {'o', 'R', 0xAE}, {'O', 'r', 0xAE}, {'O', 'R', 0xAE}, {'^', '-', 0xAF}, {'o', 'o', 0xB0}, {'+', '-', 0xB1},
    {'^', '2', 0xB2}, {'^', '3', 0xB3}, {'\'', '\'', 0xB4}, {'m', 'u', 0xB5}, {'p', '!', 0xB6}, {'P', '!', 0xB6},
    {'P', 'P', 0xB6}, {'.', '.', 0xB7}, {',', ' ', 0xB8}, {'^', '1', 0xB9}, {'^', '0', 0xBA}, {'>', '>', 0xBB},
    {'1', '4', 0xBC}, {'1', '2', 0xBD}, {'3', '4', 0xBE}, {'?', '?', 0xBF}, {'`', 'A', 0xC0}, {'\'', 'A', 0xC1},
    {'^', 'A', 0xC2}, {'~', 'A', 0xC3}, {'"', 'A', 0xC4}, {'o', 'A', 0xC5}, {'A', 'E', 0xC6}, {',', 'C', 0xC7},
    {'`', 'E', 0xC8}, {'\'', 'E', 0xC9}, {'^', 'E', 0xCA}, {'"', 'E', 0xCB}, {'`', 'I', 0xCC}, {'\'', 'I', 0xCD},
    {'^', 'I', 0xCE}, {'"', 'I', 0xCF}, {'D', 'H', 0xD0}, {'~', 'N', 0xD1}, {'`', 'O', 0xD2}, {'\'', 'O', 0xD3},
    {'^', 'O', 0xD4}, {'~', 'O', 0xD5}, {'"', 'O', 0xD6}, {'x', 'x', 0xD7}, {'/', 'O', 0xD8}, {'`', 'U', 0xD9},
    {'\'', 'U', 0xDA}, {'^', 'U', 0xDB}, {'"', 'U', 0xDC}, {'\'', 'Y', 0xDD}, {'T', 'H', 0xDE}, {'s', 's', 0xDF},
    {'`', 'a', 0xE0}, {'\'', 'a', 0xE1}, {'^', 'a', 0xE2}, {'~', 'a', 0xE3}, {'"', 'a', 0xE4}, {'o', 'a', 0xE5},
    {'a', 'e', 0xE6}, {',', 'c', 0xE7}, {'`', 'e', 0xE8}, {'\'', 'e', 0xE9}, {'^', 'e', 0xEA}, {'"', 'e', 0xEB},
    {'`', 'i', 0xEC}, {'\'', 'i', 0xED}, {'^', 'i', 0xEE}, {'"', 'i', 0xEF}, {'d', 'h', 0xF0}, {'~', 'n', 0xF1},
    {'`', 'o', 0xF2}, {'\'', 'o', 0xF3}, {'^', 'o', 0xF4}, {'~', 'o', 0xF5}, {'"', 'o', 0xF6}, {'-', ':', 0xF7},
    {'/', 'o', 0xF8}, {'`', 'u', 0xF9}, {'\'', 'u', 0xFA}, {'^', 'u', 0xFB}, {'"', 'u', 0xFC}, {'\'', 'y', 0xFD},
    {'t', 'h', 0xFE}, {'"', 'y', 0xFF},
};
// clang-format on

} // namespace

std::span<const KeyCharacters> key_characters() { return kCharacters; }

std::uint8_t compose(std::uint8_t first, std::uint8_t second) {
  for (const Composed& pair : kComposed) {
    if ((pair.first == first && pair.second == second) || (pair.first == second && pair.second == first)) {
      return pair.result;
    }
  }
  return second;
}

std::vector<MatrixRow> keyboard_rows() {
  // The function keys have no keys of the host's: those are Vitrine's own.
  return {
      {{key(kApart, "Key Esc", "Esc", "", "Escape", 1.0f, kModifier), gap(0.5f),
        key(kApart, "Key F1", "F1", "", "F1", 1.0f, kModifier), key(kApart, "Key F2", "F2", "", "F2", 1.0f, kModifier),
        key(kApart, "Key F3", "F3", "", "F3", 1.0f, kModifier), key(kApart, "Key F4", "F4", "", "F4", 1.0f, kModifier),
        gap(0.25f), key(kApart, "Key F5", "F5", "", "F5", 1.0f, kModifier),
        key(kApart, "Key F6", "F6", "", "F6", 1.0f, kModifier), key(kApart, "Key F7", "F7", "", "F7", 1.0f, kModifier),
        key(kApart, "Key F8", "F8", "", "F8", 1.0f, kModifier), gap(0.25f),
        key(kApart, "Key F9", "F9", "", "F9", 1.0f, kModifier),
        key(kApart, "Key F10", "F10", "", "F10", 1.0f, kModifier),
        key(kApart, "Key F11", "F11", "", "F11", 1.0f, kModifier),
        key(kApart, "Key F12", "F12", "", "F12", 1.0f, kModifier), gap(0.25f),
        key(47, "Key Print", "Print", "", "PrintScreen", 1.0f, kModifier),
        key(46, "Key Pause", "Pause", "", "Pause", 1.0f, kModifier)}},
      {{key(kApart, "Key `", "`", "~", "`"),
        key(58, "Key 1", "1", "!", "1"),
        key(56, "Key 2", "2", "@", "2"),
        key(48, "Key 3", "3", "#", "3"),
        key(42, "Key 4", "4", "$", "4"),
        key(40, "Key 5", "5", "%", "5"),
        key(32, "Key 6", "6", "^", "6"),
        key(26, "Key 7", "7", "&", "7"),
        key(24, "Key 8", "8", "*", "8"),
        key(16, "Key 9", "9", "(", "9"),
        key(10, "Key 0", "0", ")", "0"),
        key(8, "Key -", "-", "_", "-"),
        key(0, "Key =", "=", "+", "="),
        key(1, "Key Backspace", "Backspace", "", "Backspace", 2.0f, kModifier),
        gap(0.25f),
        key(6, "Key Insert", "Ins", "", "Insert", 1.0f, kModifier),
        key(30, "Key Home", "Home", "", "Home", 1.0f, kModifier),
        key(38, "Key Page Up", "PgUp", "", "PageUp", 1.0f, kModifier),
        gap(1.25f),
        key(kApart, "Key Keypad /", "/", "", "Keypad /", 1.0f),
        key(kApart, "Key Keypad *", "*", "", "Keypad *", 1.0f),
        key(kApart, "Key Keypad -", "-", "", "Keypad -", 1.0f)}},
      {{key(55, "Key Tab", "Tab", "", "Tab", 1.5f, kModifier),
        key(59, "Key Q", "Q", "", "Q"),
        key(57, "Key W", "W", "", "W"),
        key(49, "Key E", "E", "", "E"),
        key(43, "Key R", "R", "", "R"),
        key(41, "Key T", "T", "", "T"),
        key(33, "Key Y", "Y", "", "Y"),
        key(27, "Key U", "U", "", "U"),
        key(25, "Key I", "I", "", "I"),
        key(17, "Key O", "O", "", "O"),
        key(11, "Key P", "P", "", "P"),
        key(kApart, "Key [", "[", "{", "["),
        key(kApart, "Key ]", "]", "}", "]"),
        key(kApart, "Key \\", "\\", "|", "\\", 1.5f),
        gap(0.25f),
        key(7, "Key Delete", "Del", "", "Delete", 1.0f, kModifier),
        key(31, "Key End", "End", "", "End", 1.0f, kModifier),
        key(39, "Key Page Down", "PgDn", "", "PageDown", 1.0f, kModifier),
        gap(0.25f),
        key(kApart, "Key Keypad 7", "7", "", "Keypad 7", 1.0f),
        key(kApart, "Key Keypad 8", "8", "", "Keypad 8", 1.0f),
        key(kApart, "Key Keypad 9", "9", "", "Keypad 9", 1.0f),
        key(kApart, "Key Keypad +", "+", "", "Keypad +", 1.0f)}},
      {{key(kApart, "Key Caps Lock", "Caps Lock", "", "Caps Lock", 1.75f, kModifier), key(53, "Key A", "A", "", "A"),
        key(50, "Key S", "S", "", "S"), key(44, "Key D", "D", "", "D"), key(37, "Key F", "F", "", "F"),
        key(34, "Key G", "G", "", "G"), key(28, "Key H", "H", "", "H"), key(21, "Key J", "J", "", "J"),
        key(18, "Key K", "K", "", "K"), key(12, "Key L", "L", "", "L"), key(4, "Key ;", ";", ":", ";"),
        key(2, "Key '", "'", "\"", "'"), key(3, "Key Return", "Return", "", "Return", 2.25f, kModifier), gap(3.5f),
        key(kApart, "Key Keypad 4", "4", "", "Keypad 4", 1.0f), key(kApart, "Key Keypad 5", "5", "", "Keypad 5", 1.0f),
        key(kApart, "Key Keypad 6", "6", "", "Keypad 6", 1.0f)}},
      {{key(60, "Key Shift", "Shift", "", "Left Shift, Right Shift", 2.25f, kShift), key(51, "Key Z", "Z", "", "Z"),
        key(45, "Key X", "X", "", "X"), key(36, "Key C", "C", "", "C"), key(35, "Key V", "V", "", "V"),
        key(29, "Key B", "B", "", "B"), key(20, "Key N", "N", "", "N"), key(19, "Key M", "M", "", "M"),
        key(13, "Key ,", ",", "<", ","), key(5, "Key .", ".", ">", "."), key(9, "Key /", "/", "?", "/"),
        key(60, "Key Shift", "Shift", "", "", 2.75f, kShift), gap(1.25f),
        key(14, "Key Up", "▲", "", "Up", 1.0f, kModifier), gap(1.25f),
        key(kApart, "Key Keypad 1", "1", "", "Keypad 1", 1.0f), key(kApart, "Key Keypad 2", "2", "", "Keypad 2", 1.0f),
        key(kApart, "Key Keypad 3", "3", "", "Keypad 3", 1.0f),
        key(kApart, "Key Keypad Enter", "Enter", "", "Keypad Enter", 1.0f, kModifier)}},
      {{key(61, "Key Ctrl", "Ctrl", "", "Left Ctrl, Right Ctrl", 1.5f, kShift),
        key(63, "Key Gui", "◆", "", "Left GUI", 1.25f, kModifier),
        key(62, "Key Alt", "Alt", "", "Left Alt", 1.25f, kShift), key(52, "Key Space", "", "", "Space", 6.75f),
        key(62, "Key Right Alt", "Alt", "", "Right Alt", 1.25f, kShift),
        key(54, "Key Menu", "Menu", "", "Application", 1.25f, kModifier),
        key(61, "Key Ctrl", "Ctrl", "", "", 1.75f, kShift), gap(0.25f),
        key(22, "Key Left", "◀", "", "Left", 1.0f, kModifier), key(23, "Key Down", "▼", "", "Down", 1.0f, kModifier),
        key(15, "Key Right", "▶", "", "Right", 1.0f, kModifier), gap(0.25f),
        key(kApart, "Key Keypad 0", "0", "", "Keypad 0", 2.0f),
        key(kApart, "Key Keypad .", ".", "", "Keypad .", 1.0f)}},
  };
}

} // namespace vitrine::cores::aquariusplus
