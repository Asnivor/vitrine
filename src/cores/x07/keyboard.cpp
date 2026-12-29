// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (C) Sandro Ronco
//
// Derived from: MAME @ db241df3f0 src/mame/canon/x07.cpp (BSD-3-Clause): the keys' contacts and characters.

#include "cores/x07/keyboard.h"

#include <algorithm>
#include <cstddef>
#include <iterator>

namespace vitrine::cores::x07 {
namespace {

struct Key {
  std::uint8_t line;
  std::uint8_t bit;
  std::uint8_t characters[5]; // alone, and with Shift, Ctrl, Num and Grph
};
constexpr Key kKeys[] = {
    {8, 0, {0x0B, 0x0C, 0x0B, 0x0B, 0x0B}}, {0, 0, {0x12, 0x12, 0x12, 0x12, 0x12}},
    {0, 1, {0x16, 0x16, 0x16, 0x16, 0x16}}, {0, 2, {0x1C, 0x1C, 0x1C, 0x1C, 0x1C}},
    {0, 3, {0x1D, 0x1D, 0x1D, 0x1D, 0x1D}}, {0, 4, {0x1E, 0x1E, 0x1E, 0x1E, 0x1E}},
    {0, 5, {0x1F, 0x1F, 0x1F, 0x1F, 0x1F}}, {0, 6, {0x20, 0x20, 0x20, 0x00, 0x20}},
    {1, 0, {0x5A, 0x7A, 0x1A, 0x00, 0xE1}}, {1, 1, {0x58, 0x78, 0x18, 0x00, 0x98}},
    {1, 2, {0x43, 0x63, 0x03, 0x00, 0xE4}}, {1, 3, {0x56, 0x76, 0x16, 0x00, 0x95}},
    {1, 4, {0x42, 0x62, 0x02, 0x00, 0xED}}, {1, 5, {0x4E, 0x6E, 0x0E, 0x00, 0x89}},
    {1, 6, {0x4D, 0x6D, 0x0D, 0x30, 0xF5}}, {1, 7, {0x2C, 0x3C, 0x00, 0x00, 0x9C}},
    {2, 0, {0x41, 0x61, 0x01, 0x00, 0x88}}, {2, 1, {0x53, 0x73, 0x13, 0x00, 0x9F}},
    {2, 2, {0x44, 0x64, 0x04, 0x00, 0xEF}}, {2, 3, {0x46, 0x66, 0x06, 0x00, 0xFD}},
    {2, 4, {0x47, 0x67, 0x07, 0x00, 0x9D}}, {2, 5, {0x48, 0x68, 0x08, 0x00, 0xFE}},
    {2, 6, {0x4A, 0x6A, 0x0A, 0x31, 0xE5}}, {2, 7, {0x4B, 0x6B, 0x0B, 0x32, 0x9B}},
    {3, 0, {0x51, 0x71, 0x11, 0x00, 0x8B}}, {3, 1, {0x57, 0x77, 0x17, 0x00, 0xFB}},
    {3, 2, {0x45, 0x65, 0x05, 0x00, 0x99}}, {3, 3, {0x52, 0x72, 0x12, 0x00, 0xF6}},
    {3, 4, {0x54, 0x74, 0x14, 0x00, 0x97}}, {3, 5, {0x59, 0x79, 0x19, 0x35, 0x96}},
    {3, 6, {0x55, 0x75, 0x15, 0x34, 0x94}}, {3, 7, {0x49, 0x69, 0x09, 0x00, 0xF9}},
    {4, 0, {0x31, 0x21, 0x00, 0x00, 0xE9}}, {4, 1, {0x32, 0x22, 0x00, 0x00, 0x90}},
    {4, 2, {0x33, 0x23, 0x00, 0x00, 0x91}}, {4, 3, {0x34, 0x24, 0x00, 0x00, 0x92}},
    {4, 4, {0x35, 0x25, 0x00, 0x00, 0x93}}, {4, 5, {0x36, 0x26, 0x00, 0x00, 0xEC}},
    {4, 6, {0x37, 0x27, 0x00, 0x37, 0xE0}}, {4, 7, {0x38, 0x28, 0x00, 0x38, 0xF2}},
    {6, 0, {0x2E, 0x3E, 0x00, 0x2E, 0x9A}}, {6, 1, {0x2F, 0x3F, 0x00, 0x00, 0x80}},
    {6, 2, {0x3F, 0xA5, 0x00, 0x00, 0x00}}, {6, 3, {0x0D, 0x0D, 0x0D, 0x0D, 0x0D}},
    {6, 4, {0x4F, 0x6F, 0x0F, 0x36, 0x9E}}, {6, 5, {0x50, 0x70, 0x10, 0x00, 0xF7}},
    {6, 6, {0x40, 0x60, 0x00, 0x00, 0xE7}}, {6, 7, {0x5B, 0x7B, 0x00, 0x00, 0x84}},
    {7, 0, {0x4C, 0x6C, 0x0C, 0x33, 0xF4}}, {7, 1, {0x3B, 0x2B, 0x00, 0x00, 0x82}},
    {7, 2, {0x3A, 0x2A, 0x00, 0x00, 0x81}}, {7, 3, {0x5D, 0x7D, 0x00, 0x00, 0x85}},
    {7, 4, {0x39, 0x29, 0x00, 0x39, 0xF1}}, {7, 5, {0x30, 0x7C, 0x00, 0x00, 0x8A}},
    {7, 6, {0x2D, 0x3D, 0x00, 0x00, 0xF0}}, {7, 7, {0x3D, 0x7E, 0x00, 0x00, 0xFC}},
};

} // namespace

std::uint8_t character_of(std::size_t line, int bit, Shifted shifted) {
  const auto* key = std::find_if(std::begin(kKeys), std::end(kKeys),
                                 [&](const Key& one) { return one.line == line && one.bit == bit; });
  return key == std::end(kKeys) ? std::uint8_t{0} : key->characters[static_cast<std::size_t>(shifted)];
}

Contact contact_of(std::uint8_t character) {
  const auto* key =
      std::find_if(std::begin(kKeys), std::end(kKeys), [&](const Key& one) { return one.characters[0] == character; });
  return key == std::end(kKeys) ? Contact{} : Contact{key->line, static_cast<std::uint8_t>(1 << key->bit)};
}

// The rows as they are on the machine (a photograph, docs/x07.md), but for the cursor pad, which is a row of its own
// here: F6 is the square key in its middle. The third legend is what Num makes of a key.
std::vector<MatrixRow> keyboard_rows() {
  constexpr auto kModifier = MatrixKey::kModifier;
  constexpr auto kAccent = MatrixKey::kAccent;
  constexpr auto kShift = MatrixKey::kShift;
  return {
      {{{"Key Left", "←", "", "", 0, 3, "Left"},
        {"Key Up", "↑", "", "", 0, 4, "Up"},
        {"Key F6", "", "", "", 5, 5, "Keypad 0"},
        {"Key Down", "↓", "", "", 0, 5, "Down"},
        {"Key Right", "→", "", "", 0, 2, "Right"}},
       9.6f},
      {{{"Key F1", "F1", "", "", 5, 0, "Keypad 1", 1.0f, kAccent},
        {"Key F2", "F2", "", "", 5, 1, "Keypad 2", 1.0f, kAccent},
        {"Key F3", "F3", "", "", 5, 2, "Keypad 3", 1.0f, kAccent},
        {"Key F4", "F4", "", "", 5, 3, "Keypad 4", 1.0f, kAccent},
        {"Key F5", "F5", "", "", 5, 4, "Keypad 5", 1.0f, kAccent},
        {"", "", "", "", -1, 0, "", 0.8f},
        {"Key Ins", "Ins", "", "", 0, 0, "Insert", 1.0f, kModifier},
        {"Key Del", "Del", "", "", 0, 1, "Delete,Backspace", 1.0f, kModifier},
        {"Key Home", "Home", "Clr", "", 8, 0, "Page Up", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 0.6f},
        {"Key Off", "Off", "", "", 8, 4, "End", 1.0f, kModifier},
        {"Key On/Break", "On", "Break", "", 8, 7, "Home", 1.0f, kAccent}},
       0.8f},
      {{{"Key 1", "1", "!", "", 4, 0, "1"},
        {"Key 2", "2", "\"", "", 4, 1, "2"},
        {"Key 3", "3", "#", "", 4, 2, "3"},
        {"Key 4", "4", "$", "", 4, 3, "4"},
        {"Key 5", "5", "%", "", 4, 4, "5"},
        {"Key 6", "6", "&", "", 4, 5, "6"},
        {"Key 7", "7", "'", "7", 4, 6, "7"},
        {"Key 8", "8", "(", "8", 4, 7, "8"},
        {"Key 9", "9", ")", "9", 7, 4, "9"},
        {"Key 0", "0", "¦", "", 7, 5, "0"},
        {"Key -", "-", "=", "", 7, 6, "-"},
        {"Key ^", "^", "~", "", 7, 7, "="}},
       0.6f},
      {{{"Key Q", "Q", "", "", 3, 0, "Q"},
        {"Key W", "W", "", "", 3, 1, "W"},
        {"Key E", "E", "", "", 3, 2, "E"},
        {"Key R", "R", "", "", 3, 3, "R"},
        {"Key T", "T", "", "", 3, 4, "T"},
        {"Key Y", "Y", "", "", 3, 5, "Y"},
        {"Key U", "U", "", "4", 3, 6, "U"},
        {"Key I", "I", "", "5", 3, 7, "I"},
        {"Key O", "O", "", "6", 6, 4, "O"},
        {"Key P", "P", "", "", 6, 5, "P"},
        {"Key @", "@", "`", "", 6, 6, "`"},
        {"Key [", "[", "{", "", 6, 7, "["}},
       1.1f},
      {{{"Key Ctrl", "Ctrl", "", "", 9, 1, "Left Ctrl", 1.0f, kShift},
        {"Key A", "A", "", "", 2, 0, "A"},
        {"Key S", "S", "", "", 2, 1, "S"},
        {"Key D", "D", "", "", 2, 2, "D"},
        {"Key F", "F", "", "", 2, 3, "F"},
        {"Key G", "G", "", "", 2, 4, "G"},
        {"Key H", "H", "", "", 2, 5, "H"},
        {"Key J", "J", "", "1", 2, 6, "J"},
        {"Key K", "K", "", "2", 2, 7, "K"},
        {"Key L", "L", "", "3", 7, 0, "L"},
        {"Key ;", ";", "+", "", 7, 1, ";"},
        {"Key :", ":", "*", "", 7, 2, "'"},
        {"Key ]", "]", "}", "", 7, 3, "]"}},
       0.3f},
      {{{"Key Z", "Z", "", "", 1, 0, "Z"},
        {"Key X", "X", "", "", 1, 1, "X"},
        {"Key C", "C", "", "", 1, 2, "C"},
        {"Key V", "V", "", "", 1, 3, "V"},
        {"Key B", "B", "", "", 1, 4, "B"},
        {"Key N", "N", "", "", 1, 5, "N"},
        {"Key M", "M", "", "0", 1, 6, "M"},
        {"Key ,", ",", "<", "", 1, 7, ","},
        {"Key .", ".", ">", ".", 6, 0, "."},
        {"Key /", "/", "?", "", 6, 1, "/"},
        {"Key ?", "?", "¥", "", 6, 2, "\\"}},
       1.8f},
      {{{"Key Shift", "Shift", "", "", 9, 0, "Left Shift,Right Shift", 2.0f, kShift},
        {"", "", "", "", -1, 0, "", 1.0f},
        {"Key Num", "Num", "", "", 8, 3, "Right Alt", 1.0f, kShift},
        {"Key Grph", "Grph", "", "", 8, 2, "Right Ctrl", 1.0f, kShift},
        {"Key Space", "", "", "", 0, 6, "Space", 2.8f},
        {"", "", "", "", -1, 0, "", 2.9f},
        {"Key Return", "Return", "", "", 6, 3, "Return", 2.1f, kAccent}},
       0.3f},
  };
}

} // namespace vitrine::cores::x07
