// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/specnext/keyboard.h"

#include <string_view>

namespace vitrine::cores::specnext {
namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

struct Contact {
  std::size_t row;
  int bit;
};
constexpr Contact kCaps{0, 0};
constexpr Contact kSymbol{7, 1};

// A key that is two: the shift, the other, and its bit in registers &B0 (0) and &B1 (1).
struct Pair {
  std::string_view control;
  Contact shift;
  Contact key;
  std::size_t reg;
  int bit;
};
constexpr std::array<Pair, 16> kPairs{{
    {"Key Semi-Colon", kSymbol, {5, 1}, 0, 7},
    {"Key Quote", kSymbol, {5, 0}, 0, 6},
    {"Key Comma", kSymbol, {7, 3}, 0, 5},
    {"Key Period", kSymbol, {7, 2}, 0, 4},
    {"Key Up Cursor", kCaps, {4, 3}, 0, 3},
    {"Key Down Cursor", kCaps, {4, 4}, 0, 2},
    {"Key Left Cursor", kCaps, {3, 4}, 0, 1},
    {"Key Right Cursor", kCaps, {4, 2}, 0, 0},
    {"Key Delete", kCaps, {4, 0}, 1, 7},
    {"Key Edit", kCaps, {3, 0}, 1, 6},
    {"Key Break", kCaps, {7, 0}, 1, 5},
    {"Key Inv Video", kCaps, {3, 3}, 1, 4},
    {"Key True Video", kCaps, {3, 2}, 1, 3},
    {"Key Graph", kCaps, {4, 1}, 1, 2},
    {"Key Caps Lock", kCaps, {3, 1}, 1, 1},
    {"Key Extend Mode", kCaps, {7, 1}, 1, 0},
}};

} // namespace

const std::vector<MatrixRow>& keyboard_rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key Break", "BREAK", "", "", -1, 0, "Escape", 1.00f, kModifier},
        {"Key Edit", "EDIT", "", "", -1, 0, "Insert", 1.00f, kModifier},
        {"Key 1", "1", "!", "", 3, 0, "1"},
        {"Key 2", "2", "@", "", 3, 1, "2"},
        {"Key 3", "3", "#", "", 3, 2, "3"},
        {"Key 4", "4", "$", "", 3, 3, "4"},
        {"Key 5", "5", "%", "", 3, 4, "5"},
        {"Key 6", "6", "&", "", 4, 4, "6"},
        {"Key 7", "7", "'", "", 4, 3, "7"},
        {"Key 8", "8", "(", "", 4, 2, "8"},
        {"Key 9", "9", ")", "", 4, 1, "9"},
        {"Key 0", "0", "_", "", 4, 0, "0"},
        {"Key Delete", "DELETE", "", "", -1, 0, "Backspace", 2.00f, kModifier}}},
      {{{"Key True Video", "TRUE VIDEO", "", "", -1, 0, "Page Up", 1.25f, kModifier},
        {"Key Inv Video", "INV VIDEO", "", "", -1, 0, "Page Down", 1.25f, kModifier},
        {"Key Q", "Q", "<=", "", 2, 0, "Q"},
        {"Key W", "W", "<>", "", 2, 1, "W"},
        {"Key E", "E", ">=", "", 2, 2, "E"},
        {"Key R", "R", "<", "", 2, 3, "R"},
        {"Key T", "T", ">", "", 2, 4, "T"},
        {"Key Y", "Y", "[", "", 5, 4, "Y"},
        {"Key U", "U", "]", "", 5, 3, "U"},
        {"Key I", "I", "\xC2\xA9", "", 5, 2, "I"},
        {"Key O", "O", ";", "", 5, 1, "O"},
        {"Key P", "P", "\"", "", 5, 0, "P"},
        {"Key Return", "ENTER", "", "", 6, 0, "Return", 1.50f, kModifier}}},
      {{{"Key Caps Lock", "CAPS LOCK", "", "", -1, 0, "Caps Lock", 1.50f, kModifier},
        {"Key Graph", "GRAPH", "", "", -1, 0, "Right Alt", 1.25f, kModifier},
        {"Key A", "A", "~", "", 1, 0, "A"},
        {"Key S", "S", "|", "", 1, 1, "S"},
        {"Key D", "D", "\\", "", 1, 2, "D"},
        {"Key F", "F", "{", "", 1, 3, "F"},
        {"Key G", "G", "}", "", 1, 4, "G"},
        {"Key H", "H", "\xE2\x86\x91", "", 6, 4, "H"},
        {"Key J", "J", "-", "", 6, 3, "J"},
        {"Key K", "K", "+", "", 6, 2, "K"},
        {"Key L", "L", "=", "", 6, 1, "L"}}},
      {{{"Key Caps Shift", "CAPS SHIFT", "", "", 0, 0, "Left Shift", 2.00f, kShift},
        {"Key Extend Mode", "EXTEND MODE", "", "", -1, 0, "Tab", 1.25f, kModifier},
        {"Key Z", "Z", ":", "", 0, 1, "Z"},
        {"Key X", "X", "\xC2\xA3", "", 0, 2, "X"},
        {"Key C", "C", "?", "", 0, 3, "C"},
        {"Key V", "V", "/", "", 0, 4, "V"},
        {"Key B", "B", "*", "", 7, 4, "B"},
        {"Key N", "N", ",", "", 7, 3, "N"},
        {"Key M", "M", ".", "", 7, 2, "M"},
        {"Key Up Cursor", "\xE2\x86\x91", "", "", -1, 0, "Up", 1.00f, kModifier},
        {"Key Caps Shift", "CAPS SHIFT", "", "", 0, 0, "Left Shift", 2.75f, kShift}}},
      {{{"Key Symbol Shift", "SYMBOL SHIFT", "", "", 7, 1, "Right Shift, Left Ctrl", 1.25f, kShift},
        {"Key Semi-Colon", ";", "", "", -1, 0, ";", 1.00f, kModifier},
        {"Key Quote", "\"", "", "", -1, 0, "'", 1.00f, kModifier},
        {"Key Comma", ",", "", "", -1, 0, ",", 1.00f, kModifier},
        {"Key Period", ".", "", "", -1, 0, ".", 1.00f, kModifier},
        {"Key Space", "SPACE", "", "", 7, 0, "Space", 4.75f, kModifier},
        {"Key Left Cursor", "\xE2\x86\x90", "", "", -1, 0, "Left", 1.00f, kModifier},
        {"Key Down Cursor", "\xE2\x86\x93", "", "", -1, 0, "Down", 1.00f, kModifier},
        {"Key Right Cursor", "\xE2\x86\x92", "", "", -1, 0, "Right", 1.00f, kModifier},
        {"Key Symbol Shift", "SYMBOL SHIFT", "", "", 7, 1, "Right Shift, Left Ctrl", 2.00f, kShift}}}};
  return kRows;
}

Keyboard::Keyboard(emu::ControllerDefinition& controller) : matrix_(controller, keyboard_rows()) {
  static_assert(kPairs.size() == kExtendedKeys);
  for (std::size_t index = 0; index < kPairs.size(); ++index) {
    extended_keys_[index] = matrix_.key_index(kPairs[index].control);
  }
}

void Keyboard::sample(const emu::InputFrame& input, bool separate) {
  matrix_.sample(input);
  for (std::size_t row = 0; row < rows_.size(); ++row) {
    rows_[row] = static_cast<std::uint8_t>(matrix_.line(row));
  }
  extended_.fill(0);
  for (std::size_t index = 0; index < kPairs.size(); ++index) {
    if (!matrix_.pressed(extended_keys_[index])) {
      continue;
    }
    const Pair& pair = kPairs[index];
    extended_[pair.reg] = static_cast<std::uint8_t>(extended_[pair.reg] | (1 << pair.bit));
    if (!separate) {
      press(pair.shift.row, pair.shift.bit);
      press(pair.key.row, pair.key.bit);
    }
  }
}

std::uint8_t Keyboard::read(std::uint8_t select) const {
  int down = 0;
  for (std::size_t row = 0; row < rows_.size(); ++row) {
    if (((select >> row) & 1) == 0) {
      down |= rows_[row];
    }
  }
  return static_cast<std::uint8_t>(~down & 0x1F);
}

} // namespace vitrine::cores::specnext
