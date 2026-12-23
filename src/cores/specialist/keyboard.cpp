// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/specialist/keyboard.h"

#include <initializer_list>
#include <utility>

namespace vitrine::cores::specialist {
namespace {

constexpr std::uint8_t kRowMask = 0x3F;

// The contacts lie as the keys do: twelve keys a row, the first on column 11, and the rows from the top key row (row
// 5, PB7) down to the space bar's (row 0, PB2).
struct Cap {
  const char* control;
  const char* label;
  const char* shifted;
  const char* third;
  const char* host;
  float width = 1.0f;
  std::uint8_t look = MatrixKey::kPlain;
};

MatrixRow row_of(int row, std::initializer_list<Cap> caps, float indent) {
  MatrixRow out;
  out.indent = indent;
  int column = Keyboard::kColumns - 1;
  for (const Cap& cap : caps) {
    out.keys.push_back({cap.control, cap.label, cap.shifted, cap.third, column, row, cap.host, cap.width, cap.look});
    --column;
  }
  return out;
}

MatrixKey shift_key() { return {"Key Shift", "НР", "", "", -1, 0, "Left Shift, Right Shift", 1.5f, MatrixKey::kShift}; }

// The letters stand in the Russian typewriter's order (ЙЦУКЕН), each with the Latin letter it sounds like.
std::vector<MatrixRow> rows_of(KeyboardKind kind) {
  constexpr auto kModifier = MatrixKey::kModifier;
  constexpr auto kAccent = MatrixKey::kAccent;
  std::vector<MatrixRow> rows;
  if (kind == KeyboardKind::Original) {
    rows.push_back(row_of(5,
                          {{"Key F1", "F1", "", "", "Keypad 1", 1.0f, kAccent},
                           {"Key F2", "F2", "", "", "Keypad 2", 1.0f, kAccent},
                           {"Key F3", "F3", "", "", "Keypad 3", 1.0f, kAccent},
                           {"Key F4", "F4", "", "", "Keypad 4", 1.0f, kAccent},
                           {"Key F5", "F5", "", "", "Keypad 5", 1.0f, kAccent},
                           {"Key F6", "F6", "", "", "Keypad 6", 1.0f, kAccent},
                           {"Key F7", "F7", "", "", "Keypad 7", 1.0f, kAccent},
                           {"Key F8", "F8", "", "", "Keypad 8", 1.0f, kAccent},
                           {"Key F9", "F9", "", "", "Keypad 9", 1.0f, kAccent},
                           {"Key F10", "F10", "", "", "Keypad 0", 1.0f, kAccent},
                           {"Key F11", "F11", "", "", "Keypad ., Keypad *", 1.0f, kAccent},
                           {"Key Clear", "СТР", "", "", "Delete", 1.0f, kModifier}},
                          0.0f));
  } else {
    rows.push_back(row_of(5,
                          {{"Key Esc", "АР2", "", "", "Escape", 1.0f, kModifier},
                           {"Key F10", "F10", "", "", "Keypad 0", 1.0f, kAccent},
                           {"Key F1", "F1", "", "", "Keypad 1", 1.0f, kAccent},
                           {"Key F2", "F2", "", "", "Keypad 2", 1.0f, kAccent},
                           {"Key F3", "F3", "", "", "Keypad 3", 1.0f, kAccent},
                           {"Key F4", "F4", "", "", "Keypad 4", 1.0f, kAccent},
                           {"Key F5", "F5", "", "", "Keypad 5", 1.0f, kAccent},
                           {"Key F6", "F6", "", "", "Keypad 6", 1.0f, kAccent},
                           {"Key F7", "F7", "", "", "Keypad 7", 1.0f, kAccent},
                           {"Key F8", "F8", "", "", "Keypad 8", 1.0f, kAccent},
                           {"Key F9", "F9", "", "", "Keypad 9", 1.0f, kAccent},
                           {"Key Clear", "СТР", "", "", "Delete", 1.0f, kModifier}},
                          0.0f));
  }
  rows.push_back(row_of(4,
                        {{"Key ;", ";", "+", "", ";"},
                         {"Key 1", "1", "!", "", "1"},
                         {"Key 2", "2", "\"", "", "2"},
                         {"Key 3", "3", "#", "", "3"},
                         {"Key 4", "4", "¤", "", "4"},
                         {"Key 5", "5", "%", "", "5"},
                         {"Key 6", "6", "&", "", "6"},
                         {"Key 7", "7", "'", "", "7"},
                         {"Key 8", "8", "(", "", "8"},
                         {"Key 9", "9", ")", "", "9"},
                         {"Key 0", "0", "", "", "0"},
                         {"Key -", "-", "=", "", "-"}},
                        0.0f));
  rows.push_back(row_of(3,
                        {{"Key J", "J", "", "Й", "J"},
                         {"Key C", "C", "", "Ц", "C"},
                         {"Key U", "U", "", "У", "U"},
                         {"Key K", "K", "", "К", "K"},
                         {"Key E", "E", "", "Е", "E"},
                         {"Key N", "N", "", "Н", "N"},
                         {"Key G", "G", "", "Г", "G"},
                         {"Key [", "[", "", "Ш", "["},
                         {"Key ]", "]", "", "Щ", "]"},
                         {"Key Z", "Z", "", "З", "Z"},
                         {"Key H", "H", "", "Х", "H"},
                         {"Key :", ":", "*", "", "'"}},
                        0.5f));
  rows.push_back(row_of(2,
                        {{"Key F", "F", "", "Ф", "F"},
                         {"Key Y", "Y", "", "Ы", "Y"},
                         {"Key W", "W", "", "В", "W"},
                         {"Key A", "A", "", "А", "A"},
                         {"Key P", "P", "", "П", "P"},
                         {"Key R", "R", "", "Р", "R"},
                         {"Key O", "O", "", "О", "O"},
                         {"Key L", "L", "", "Л", "L"},
                         {"Key D", "D", "", "Д", "D"},
                         {"Key V", "V", "", "Ж", "V"},
                         {"Key \\", "\\", "", "Э", "\\"},
                         {"Key .", ".", ">", "", "."}},
                        0.5f));
  MatrixRow lower = row_of(1,
                           {{"Key Q", "Q", "", "Я", "Q"},
                            {"Key ^", "^", "", "Ч", "="},
                            {"Key S", "S", "", "С", "S"},
                            {"Key M", "M", "", "М", "M"},
                            {"Key I", "I", "", "И", "I"},
                            {"Key T", "T", "", "Т", "T"},
                            {"Key X", "X", "", "Ь", "X"},
                            {"Key B", "B", "", "Б", "B"},
                            {"Key @", "@", "", "Ю", "`"},
                            {"Key ,", ",", "<", "", ","},
                            {"Key /", "/", "?", "", "/"},
                            {"Key Backspace", "ЗБ", "", "", "Backspace", 1.0f, kModifier}},
                           0.0f);
  lower.keys.insert(lower.keys.begin(), shift_key());
  rows.push_back(std::move(lower));
  if (kind == KeyboardKind::Original) {
    rows.push_back(row_of(0,
                          {{"Key Rus/Lat", "Р/Л", "", "", "CapsLock, Left Alt", 1.0f, kModifier},
                           {"Key Home", "↖", "", "", "Home", 1.0f, kModifier},
                           {"Key Up", "↑", "", "", "Up", 1.0f, kModifier},
                           {"Key Down", "↓", "", "", "Down", 1.0f, kModifier},
                           {"Key Tab", "ТАБ", "", "", "Tab", 1.0f, kModifier},
                           {"Key Esc", "АР2", "", "", "Escape", 1.0f, kModifier},
                           {"Key Space", "", "", "", "Space", 3.0f},
                           {"Key Left", "←", "", "", "Left", 1.0f, kModifier},
                           {"Key Repeat", "ПВ", "", "", "Left Ctrl, Right Ctrl", 1.0f, kModifier},
                           {"Key Right", "→", "", "", "Right", 1.0f, kModifier},
                           {"Key Line Feed", "ПС", "", "", "End", 1.0f, kModifier},
                           {"Key Enter", "ВК", "", "", "Return", 1.0f, kModifier}},
                          0.0f));
  } else {
    // two contacts of the row have no key
    MatrixRow bottom = row_of(0,
                              {{"Key Rus/Lat", "Р/Л", "", "", "CapsLock, Left Alt", 1.0f, kModifier},
                               {"Key Home", "↖", "", "", "Home", 1.0f, kModifier},
                               {"Key Up", "↑", "", "", "Up", 1.0f, kModifier},
                               {"Key Down", "↓", "", "", "Down", 1.0f, kModifier},
                               {"", "", "", "", ""},
                               {"", "", "", "", ""},
                               {"Key Space", "", "", "", "Space", 5.0f},
                               {"Key Left", "←", "", "", "Left", 1.0f, kModifier},
                               {"Key Tab", "ТАБ", "", "", "Tab", 1.0f, kModifier},
                               {"Key Right", "→", "", "", "Right", 1.0f, kModifier},
                               {"Key Line Feed", "ПС", "", "", "End", 1.0f, kModifier},
                               {"Key Enter", "ВК", "", "", "Return", 1.0f, kModifier}},
                              0.0f);
    std::erase_if(bottom.keys, [](const MatrixKey& key) { return *key.control == '\0'; });
    rows.push_back(std::move(bottom));
  }
  return rows;
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller, KeyboardKind kind)
    : matrix_(controller, rows_of(kind)), shift_(matrix_.key_index("Key Shift")) {}

std::uint8_t Keyboard::rows(std::uint16_t columns_driven) const {
  std::uint32_t down = 0;
  for (std::size_t column = 0; column < kColumns; ++column) {
    if (((columns_driven >> column) & 1) == 0) {
      down |= matrix_.line(column);
    }
  }
  return static_cast<std::uint8_t>(~down & kRowMask);
}

std::uint16_t Keyboard::columns(std::uint8_t rows_driven) const {
  std::uint16_t out = 0;
  for (std::size_t column = 0; column < kColumns; ++column) {
    if ((matrix_.line(column) & ~static_cast<std::uint32_t>(rows_driven) & kRowMask) == 0) {
      out = static_cast<std::uint16_t>(out | (1u << column));
    }
  }
  return out;
}

std::map<std::string, std::string> Keyboard::bindings() {
  auto out = MatrixKeyboard::bindings(rows_of(KeyboardKind::Mx));
  for (auto& [control, host] : MatrixKeyboard::bindings(rows_of(KeyboardKind::Original))) {
    out[control] = std::move(host);
  }
  return out;
}

} // namespace vitrine::cores::specialist
