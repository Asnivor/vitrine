// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The two matrices are those MAME's Radio-86RK drivers list (src/mame/ussr/radio86.cpp, BSD-3-Clause, Miodrag
// Milanovic). The rows are the magazine's drawing of the Radio-86RK's keyboard and the MS 7007's own.

#include "cores/orion128/keyboard.h"

#include <cstddef>

namespace vitrine::cores::orion128 {
namespace {

constexpr int kColumns = 8;
constexpr int kPortCLines = 8; // the matrix lines of port C's pins follow port B's

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;
constexpr auto kShift = MatrixKey::kShift;

// A key on a column and row of port B.
MatrixKey key(int column, int row, const char* control, const char* label, const char* shifted, const char* cyrillic,
              const char* host, float width = 1.0f, std::uint8_t look = kPlain) {
  return {control, label, shifted, cyrillic, column, row, host, width, look};
}
// A key read on a pin of port C.
MatrixKey key_c(int column, int pin, const char* control, const char* label, const char* shifted, const char* cyrillic,
                const char* host, float width = 1.0f, std::uint8_t look = kPlain) {
  return key(kPortCLines + column, pin, control, label, shifted, cyrillic, host, width, look);
}
MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

std::vector<MatrixRow> rk_rows() {
  return {{{key(0, 0, "Key Home", "↖", "", "", "Home", 1.0f, kModifier),
            key(0, 1, "Key Clear", "СТР", "", "", "PageUp", 1.0f, kModifier),
            key(0, 2, "Key Esc", "АР2", "", "", "PageDown", 1.0f, kModifier),
            key(0, 3, "Key F1", "F1", "", "", "Keypad 1", 1.0f, kModifier),
            key(0, 4, "Key F2", "F2", "", "", "Keypad 2", 1.0f, kModifier),
            key(0, 5, "Key F3", "F3", "", "", "Keypad 3", 1.0f, kModifier),
            key(0, 6, "Key F4", "F4", "", "", "Keypad 4", 1.0f, kModifier),
            key(0, 7, "Key F5", "F5", "", "", "Keypad 5", 1.0f, kModifier), gap(1.0f),
            key(1, 4, "Key Left", "←", "", "", "Left", 1.0f, kModifier),
            key(1, 6, "Key Right", "→", "", "", "Right", 1.0f, kModifier),
            key(1, 5, "Key Up", "↑", "", "", "Up", 1.0f, kModifier),
            key(1, 7, "Key Down", "↓", "", "", "Down", 1.0f, kModifier)}},
          {{key(3, 3, "Key ;", ";", "+", "", ";"), key(2, 1, "Key 1", "1", "!", "", "1"),
            key(2, 2, "Key 2", "2", "\"", "", "2"), key(2, 3, "Key 3", "3", "#", "", "3"),
            key(2, 4, "Key 4", "4", "¤", "", "4"), key(2, 5, "Key 5", "5", "%", "", "5"),
            key(2, 6, "Key 6", "6", "&", "", "6"), key(2, 7, "Key 7", "7", "'", "", "7"),
            key(3, 0, "Key 8", "8", "(", "", "8"), key(3, 1, "Key 9", "9", ")", "", "9"),
            key(2, 0, "Key 0", "0", "", "", "0"), key(3, 5, "Key -", "-", "=", "", "-"),
            key(1, 3, "Key Back", "ЗБ", "", "", "Backspace", 1.0f, kModifier)}},
          {{key(5, 2, "Key J", "J", "", "Й", "J"), key(4, 3, "Key C", "C", "", "Ц", "C"),
            key(6, 5, "Key U", "U", "", "У", "U"), key(5, 3, "Key K", "K", "", "К", "K"),
            key(4, 5, "Key E", "E", "", "Е", "E"), key(5, 6, "Key N", "N", "", "Н", "N"),
            key(4, 7, "Key G", "G", "", "Г", "G"), key(7, 3, "Key [", "[", "", "Ш", "["),
            key(7, 5, "Key ]", "]", "", "Щ", "]"), key(7, 2, "Key Z", "Z", "", "З", "Z"),
            key(5, 0, "Key H", "H", "", "Х", "H"), key(3, 2, "Key :", ":", "*", "", "'"),
            key(1, 1, "Key End", "ПС", "", "", "End", 1.0f, kModifier)}},
          {{key_c(0, 6, "Key Ctrl", "УС", "", "", "Left Ctrl, Right Ctrl", 1.0f, kShift),
            key(4, 6, "Key F", "F", "", "Ф", "F"), key(7, 1, "Key Y", "Y", "", "Ы", "Y"),
            key(6, 7, "Key W", "W", "", "В", "W"), key(4, 1, "Key A", "A", "", "А", "A"),
            key(6, 0, "Key P", "P", "", "П", "P"), key(6, 2, "Key R", "R", "", "Р", "R"),
            key(5, 7, "Key O", "O", "", "О", "O"), key(5, 4, "Key L", "L", "", "Л", "L"),
            key(4, 4, "Key D", "D", "", "Д", "D"), key(6, 6, "Key V", "V", "", "Ж", "V"),
            key(7, 4, "Key \\", "\\", "", "Э", "\\"), key(3, 6, "Key .", ".", ">", "", "."),
            key(1, 2, "Key Enter", "ВК", "", "", "Return", 1.0f, kModifier)}},
          {{key_c(0, 5, "Key Shift", "СС", "", "", "Left Shift, Right Shift", 1.0f, kShift),
            key(6, 1, "Key Q", "Q", "", "Я", "Q"), key(7, 6, "Key ^", "^", "", "Ч", "`"),
            key(6, 3, "Key S", "S", "", "С", "S"), key(5, 5, "Key M", "M", "", "М", "M"),
            key(5, 1, "Key I", "I", "", "И", "I"), key(6, 4, "Key T", "T", "", "Т", "T"),
            key(7, 0, "Key X", "X", "", "Ь", "X"), key(4, 2, "Key B", "B", "", "Б", "B"),
            key(4, 0, "Key @", "@", "", "Ю", "Insert"), key(3, 4, "Key ,", ",", "<", "", ","),
            key(3, 7, "Key /", "/", "?", "", "/"),
            key_c(0, 7, "Key Rus/Lat", "РУС", "", "", "CapsLock, Left Alt", 1.0f, kModifier)}},
          {{gap(2.0f), key(1, 0, "Key Tab", "ТАБ", "", "", "Tab", 1.0f, kModifier),
            key(7, 7, "Key Space", "", "", "", "Space", 7.0f), gap(3.0f)}}};
}

// The digits are the shifted characters here: the ROMs for this keyboard, and MAME, have them so.
std::vector<MatrixRow> ms7007_rows() {
  return {{{key(1, 2, "Key K1", "K1", "", "", "Keypad /", 1.5f, kModifier), gap(0.25f),
            key(1, 3, "Key K2", "K2", "", "", "Keypad *", 1.5f, kModifier),
            key(1, 4, "Key K3", "K3", "", "", "ScrollLock", 1.5f, kModifier),
            key(1, 5, "Key K4", "K4", "", "", "PrintScreen", 1.5f, kModifier),
            key(1, 6, "Key K5", "K5", "", "", "Application", 1.5f, kModifier), gap(0.25f),
            key(7, 3, "Key Help", "ПОМ", "", "", "", 1.5f, kModifier),
            key(7, 4, "Key Home", "УСТ", "", "", "Home", 1.5f, kModifier),
            key(0, 3, "Key Clear", "ИСП", "", "", "PageUp", 1.5f, kModifier),
            key(0, 4, "Key End", "СБР", "", "", "End", 1.5f, kModifier)}},
          {{key_c(1, 6, "Key Esc", "АР2", "", "", "PageDown", 1.0f, kModifier), key_c(1, 7, "Key ;", ";", "+", "", ";"),
            key(2, 2, "Key 1", "!", "1", "", "1"), key(2, 3, "Key 2", "\"", "2", "", "2"),
            key(2, 4, "Key 3", "#", "3", "", "3"), key(1, 7, "Key 4", "¤", "4", "", "4"),
            key(2, 5, "Key 5", "%", "5", "", "5"), key(2, 6, "Key 6", "&", "6", "", "6"),
            key(1, 0, "Key 7", "'", "7", "", "7"), key(1, 1, "Key 8", "(", "8", "", "8"),
            key(0, 1, "Key 9", ")", "9", "", "9"), key(0, 0, "Key 0", "", "0", "", "0"),
            key(0, 6, "Key -", "=", "-", "", "-"), key(0, 5, "Key /", "/", "?", "", "/"),
            key(6, 4, "Key Back", "ЗБ", "", "", "Backspace", 1.0f, kModifier)}},
          {{key_c(2, 6, "Key Tab", "ТАБ", "", "", "Tab", 1.5f, kModifier), key_c(2, 7, "Key J", "J", "", "Й", "J"),
            key(3, 2, "Key C", "C", "", "Ц", "C"), key(3, 3, "Key U", "U", "", "У", "U"),
            key(3, 4, "Key K", "K", "", "К", "K"), key(2, 7, "Key E", "E", "", "Е", "E"),
            key(3, 5, "Key N", "N", "", "Н", "N"), key(3, 6, "Key G", "G", "", "Г", "G"),
            key(2, 0, "Key [", "[", "", "Ш", "["), key(2, 1, "Key ]", "]", "", "Щ", "]"),
            key(7, 1, "Key Z", "Z", "", "З", "Z"), key(7, 0, "Key H", "H", "", "Х", "H"),
            key(0, 7, "Key :", ":", "*", "", "'"), key(5, 2, "Key ~", "~", "", "", "")}},
          {{key_c(5, 6, "Key Ctrl", "СУ", "", "", "Left Ctrl, Right Ctrl", 1.75f, kShift),
            key_c(3, 7, "Key F", "F", "", "Ф", "F"), key(4, 2, "Key Y", "Y", "", "Ы", "Y"),
            key(4, 3, "Key W", "W", "", "В", "W"), key(4, 4, "Key A", "A", "", "А", "A"),
            key(3, 7, "Key P", "P", "", "П", "P"), key(4, 5, "Key R", "R", "", "Р", "R"),
            key(4, 6, "Key O", "O", "", "О", "O"), key(3, 0, "Key L", "L", "", "Л", "L"),
            key(3, 1, "Key D", "D", "", "Д", "D"), key(6, 1, "Key V", "V", "", "Ж", "V"),
            key(6, 0, "Key \\", "\\", "", "Э", "\\"), key(6, 6, "Key .", ">", ".", "", "."),
            key(7, 7, "Key Enter", "ВК", "", "", "Return", 1.25f, kModifier)}},
          {{key_c(5, 5, "Key Shift", "ВР", "", "", "Left Shift, Right Shift", 1.25f, kShift),
            key_c(5, 7, "Key Rus/Lat", "АЛФ", "", "", "CapsLock, Left Alt", 1.0f, kModifier),
            key_c(4, 7, "Key Q", "Q", "", "Я", "Q"), key(5, 3, "Key S", "S", "", "С", "S"),
            key(5, 4, "Key M", "M", "", "М", "M"), key(4, 7, "Key I", "I", "", "И", "I"),
            key(5, 5, "Key T", "T", "", "Т", "T"), key(5, 6, "Key X", "X", "", "Ь", "X"),
            key(4, 0, "Key B", "B", "", "Б", "B"), key(4, 1, "Key @", "@", "", "Ю", "Insert"),
            key(5, 1, "Key ,", "<", ",", "", ","), key_c(5, 5, "Key Shift", "ВР", "", "", "", 1.25f, kShift)}},
          {{gap(3.0f), key(5, 7, "Key Space", "", "", "", "Space", 6.0f), gap(0.5f),
            key(5, 0, "Key Left", "←", "", "", "Left", 1.0f, kModifier),
            key(7, 5, "Key Up", "↑", "", "", "Up", 1.0f, kModifier),
            key(6, 5, "Key Down", "↓", "", "", "Down", 1.0f, kModifier),
            key(6, 7, "Key Right", "→", "", "", "Right", 1.0f, kModifier)}},
          {{key_c(6, 6, "Key Pad 0", "0", "", "", "Keypad 0", 1.0f, kAccent),
            key_c(6, 7, "Key Pad 1", "1", "", "", "Keypad 1", 1.0f, kAccent),
            key_c(7, 7, "Key Pad 2", "2", "", "", "Keypad 2", 1.0f, kAccent),
            key_c(0, 7, "Key Pad 3", "3", "", "", "Keypad 3", 1.0f, kAccent),
            key(6, 2, "Key Pad 4", "4", "", "", "Keypad 4", 1.0f, kAccent),
            key(7, 2, "Key Pad 5", "5", "", "", "Keypad 5", 1.0f, kAccent),
            key(0, 2, "Key Pad 6", "6", "", "", "Keypad 6", 1.0f, kAccent),
            key_c(6, 5, "Key Pad 7", "7", "", "", "Keypad 7", 1.0f, kAccent),
            key_c(7, 5, "Key Pad 8", "8", "", "", "Keypad 8", 1.0f, kAccent),
            key_c(0, 5, "Key Pad 9", "9", "", "", "Keypad 9", 1.0f, kAccent),
            key_c(7, 6, "Key Pad .", ".", "", "", "Keypad .", 1.0f, kAccent),
            key(6, 3, "Key Pad +", "+", "", "", "Numlock", 1.0f, kAccent),
            key_c(2, 5, "Key Pad -", "-", "", "", "Keypad -", 1.0f, kAccent),
            key_c(0, 6, "Key Pad Enter", "ВВОД", "", "", "Keypad Enter", 1.5f, kAccent)}}};
}

std::vector<MatrixRow> rows_of(KeyboardKind kind) { return kind == KeyboardKind::Rk ? rk_rows() : ms7007_rows(); }

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller, KeyboardKind kind)
    : kind_(kind), matrix_(controller, rows_of(kind)) {}

std::uint8_t Keyboard::port_b(std::uint8_t columns_driven) const {
  std::uint32_t down = 0;
  for (int column = 0; column < kColumns; ++column) {
    if (((columns_driven >> column) & 1) == 0) {
      down |= matrix_.line(static_cast<std::size_t>(column));
    }
  }
  return static_cast<std::uint8_t>(~down);
}

std::uint8_t Keyboard::port_c(std::uint8_t columns_driven) const {
  std::uint32_t down = 0;
  for (int column = 0; column < kColumns; ++column) {
    if (kind_ == KeyboardKind::Rk || ((columns_driven >> column) & 1) == 0) {
      down |= matrix_.line(static_cast<std::size_t>(kPortCLines + column));
    }
  }
  return static_cast<std::uint8_t>(~down & kPortCKeys);
}

std::map<std::string, std::string> Keyboard::bindings() {
  auto bindings = MatrixKeyboard::bindings(rk_rows());
  bindings.merge(MatrixKeyboard::bindings(ms7007_rows()));
  return bindings;
}

} // namespace vitrine::cores::orion128
