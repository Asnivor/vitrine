// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The places in the matrix are those of the machines' circuit diagrams and of MAME's BK driver (src/mame/ussr/bk.cpp,
// BSD-3-Clause, Miodrag Milanovic); the rows and legends are the machines', from photographs.

#include "cores/bk/keyboard.h"

namespace vitrine::cores::bk {
namespace {

using devices::K1801Vp014;

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;
constexpr auto kShift = MatrixKey::kShift;
// The BK-0010's yellow editing keys and its red СУ.
constexpr auto kEditing = static_cast<std::uint8_t>(MatrixKey::kModifier | MatrixKey::kAccent);
constexpr auto kRedShift = static_cast<std::uint8_t>(MatrixKey::kSticky | MatrixKey::kAccent);

constexpr int kSpaceLine = K1801Vp014::kLines; // the space bar has no place of its own
constexpr int kSpaceKey = 4 * K1801Vp014::kColumns;

MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }
MatrixKey space(float width) { return {"Key Space", "", "", "", kSpaceLine, 0, "Space", width}; }

const std::vector<MatrixRow>& mechanical_rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key Repeat", "ПОВТ", "", "", 0, 1, "Insert", 1.0f, kModifier},
        {"Key KT", "КТ", "", "", 0, 3, "Keypad *", 1.0f, kModifier},
        {"Key Erase Right", "↦", "", "", 1, 3, "Keypad -", 1.0f, kModifier},
        {"Key Close Up", "|←", "", "", 2, 6, "Delete", 1.0f, kModifier},
        {"Key Open Up", "|→", "", "", 2, 7, "Keypad +", 1.0f, kModifier},
        {"Key Show Controls", "ИНД СУ", "", "", 0, 2, "Keypad .", 1.0f, kModifier},
        {"Key Block Editing", "БЛОК РЕД", "", "", 0, 4, "Keypad Enter", 1.0f, kModifier},
        {"Key Step", "ШАГ", "", "", 0, 0, "Keypad /", 1.0f, kModifier},
        {"Key Clear", "СБР", "", "", 1, 4, "Home, Keypad 7", 1.0f, kModifier},
        {"Key Stop", "СТОП", "", "", -1, 0, "End", 2.0f, kAccent}},
       2.0f},
      {{{"Key Shift", "⇧", "", "", -1, 0, "Left Shift, Right Shift", 1.0f, kShift},
        {"Key ;", ";", "+", "", 5, 3, ";"},
        {"Key 1", "1", "!", "", 4, 1, "1"},
        {"Key 2", "2", "\"", "", 4, 2, "2"},
        {"Key 3", "3", "#", "", 4, 3, "3"},
        {"Key 4", "4", "¤", "", 4, 4, "4"},
        {"Key 5", "5", "%", "", 4, 5, "5"},
        {"Key 6", "6", "&", "", 4, 6, "6"},
        {"Key 7", "7", "'", "", 4, 7, "7"},
        {"Key 8", "8", "(", "", 5, 0, "8"},
        {"Key 9", "9", ")", "", 5, 1, "9"},
        {"Key 0", "0", "", "", 4, 0, "0"},
        {"Key -", "-", "=", "", 5, 5, "-"},
        {"Key /", "/", "?", "", 5, 7, "/"},
        {"Key Backspace", "⌫", "", "", 3, 0, "Backspace", 1.5f, kModifier}},
       0.0f},
      {{{"Key Tab", "ТАБ", "", "", 1, 1, "Tab", 1.5f, kModifier},
        {"Key J", "J", "", "Й", 7, 2, "J"},
        {"Key C", "C", "", "Ц", 6, 3, "C"},
        {"Key U", "U", "", "У", 8, 5, "U"},
        {"Key K", "K", "", "К", 7, 3, "K"},
        {"Key E", "E", "", "Е", 6, 5, "E"},
        {"Key N", "N", "", "Н", 7, 6, "N"},
        {"Key G", "G", "", "Г", 6, 7, "G"},
        {"Key [", "[", "", "Ш", 9, 3, "["},
        {"Key ]", "]", "", "Щ", 9, 5, "]"},
        {"Key Z", "Z", "", "З", 9, 2, "Z"},
        {"Key H", "H", "", "Х", 7, 0, "H"},
        {"Key :", ":", "*", "", 5, 2, "'"},
        {"Key _", "}", "", "Ъ", 9, 7, "PageUp"},
        {"Key Up Case", "ВС", "", "", 2, 3, "Keypad 0", 1.0f, kModifier}},
       0.0f},
      {{{"Key Ctrl", "СУ", "", "", -1, 0, "Left Ctrl, Right Ctrl", 1.0f, kShift},
        {"Key F", "F", "", "Ф", 6, 6, "F"},
        {"Key Y", "Y", "", "Ы", 9, 1, "Y"},
        {"Key W", "W", "", "В", 8, 7, "W"},
        {"Key A", "A", "", "А", 6, 1, "A"},
        {"Key P", "P", "", "П", 8, 0, "P"},
        {"Key R", "R", "", "Р", 8, 2, "R"},
        {"Key O", "O", "", "О", 7, 7, "O"},
        {"Key L", "L", "", "Л", 7, 4, "L"},
        {"Key D", "D", "", "Д", 6, 4, "D"},
        {"Key V", "V", "", "Ж", 8, 6, "V"},
        {"Key \\", "\\", "", "Э", 9, 4, "\\"},
        {"Key .", ".", ">", "", 5, 6, "."},
        {"Key Enter", "ВВОД", "", "", 1, 2, "Return", 2.5f, kModifier}},
       0.0f},
      {{{"Key Capitals", "ЗАГЛ", "", "", -1, 0, "CapsLock", 1.0f, kModifier},
        {"Key Small", "СТР", "", "", -1, 0, "Right Alt", 1.0f, kModifier},
        {"Key Q", "Q", "", "Я", 8, 1, "Q"},
        {"Key ^", "¬", "", "Ч", 9, 6, "="},
        {"Key S", "S", "", "С", 8, 3, "S"},
        {"Key M", "M", "", "М", 7, 5, "M"},
        {"Key I", "I", "", "И", 7, 1, "I"},
        {"Key T", "T", "", "Т", 8, 4, "T"},
        {"Key X", "X", "", "Ь", 9, 0, "X"},
        {"Key B", "B", "", "Б", 6, 2, "B"},
        {"Key @", "@", "", "Ю", 6, 0, "`"},
        {"Key ,", ",", "<", "", 5, 4, ","},
        {"Key Left", "←", "", "", 1, 0, "Left", 1.0f, kModifier},
        {"Key Up", "↑", "", "", 3, 2, "Up", 1.0f, kModifier},
        {"Key Right", "→", "", "", 3, 1, "Right", 1.0f, kModifier}},
       0.0f},
      {{{"Key Russian", "РУС", "", "", 1, 6, "PageDown", 1.0f, kModifier},
        {"Key Alternate", "АР2", "", "", -1, 0, "Left Alt", 1.0f, kShift},
        space(7.0f),
        {"Key Latin", "ЛАТ", "", "", 1, 7, "Keypad 5", 1.0f, kModifier},
        gap(1.0f),
        {"Key Down", "↓", "", "", 3, 3, "Down", 1.0f, kModifier}},
       2.0f}};
  return kRows;
}

// Sixteen columns of equal keys in four colours. Two of the blank ones are in the matrix and get a legend here: КТ and
// КРАСНЫЙ. The others are gaps.
const std::vector<MatrixRow>& membrane_rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key Alternate", "НР", "", "", -1, 0, "Left Alt", 1.0f, kShift},
        {"Key Ctrl", "СУ", "", "", -1, 0, "Left Ctrl, Right Ctrl", 1.0f, kRedShift},
        {"Key Stop", "СТОП", "", "", -1, 0, "End", 1.0f, kAccent},
        {"Key Step", "ШАГ", "", "", 0, 0, "Keypad /", 1.0f, kAccent},
        {"Key Show Controls", "ИНД СУ", "", "", 0, 2, "Keypad .", 1.0f, kAccent},
        {"Key Block Editing", "БЛОК РЕД", "", "", 0, 4, "Keypad Enter", 1.0f, kAccent},
        {"Key Graphics", "ГРАФ", "", "", 0, 5, "Keypad 1", 1.0f, kAccent},
        {"Key Draw", "ЗАП", "", "", 0, 6, "Keypad 2", 1.0f, kAccent},
        {"Key Erase", "СТИР", "", "", 0, 7, "Keypad 3", 1.0f, kAccent},
        {"Key Tab Set", "УСТ ТАБ", "", "", 1, 5, "Keypad 4", 1.0f, kAccent},
        {"Key Tab Clear", "СБР ТАБ", "", "", 2, 0, "Keypad 6", 1.0f, kAccent},
        {"Key Red", "КРАСН", "", "", 2, 1, "Keypad 8", 1.0f, kModifier},
        {"Key Up Case", "ВС", "", "", 2, 3, "Keypad 0", 1.0f, kAccent},
        {"Key Clear", "СБР РП", "", "", 1, 4, "Keypad 7", 1.0f, kAccent},
        {"Key Graphics Tab", "ГТ", "", "", 2, 4, "Keypad 9", 1.0f, kAccent},
        {"Key Erase Right", "СБР ↦", "", "", 1, 3, "Keypad -", 1.0f, kEditing}},
       0.0f},
      {{{"Key ;", ";", "+", "", 5, 3, ";"},
        {"Key 1", "1", "!", "", 4, 1, "1"},
        {"Key 2", "2", "\"", "", 4, 2, "2"},
        {"Key 3", "3", "#", "", 4, 3, "3"},
        {"Key 4", "4", "¤", "", 4, 4, "4"},
        {"Key 5", "5", "%", "", 4, 5, "5"},
        {"Key 6", "6", "&", "", 4, 6, "6"},
        {"Key 7", "7", "'", "", 4, 7, "7"},
        {"Key 8", "8", "(", "", 5, 0, "8"},
        {"Key 9", "9", ")", "", 5, 1, "9"},
        {"Key 0", "0", "", "", 4, 0, "0"},
        {"Key -", "-", "=", "", 5, 5, "-"},
        {"Key Up Left", "↖", "", "", 3, 4, "Right Alt+Up", 1.0f, kEditing},
        {"Key Up", "↑", "", "", 3, 2, "Up", 1.0f, kEditing},
        {"Key Up Right", "↗", "", "", 3, 5, "Right Alt+Right", 1.0f, kEditing},
        {"Key Repeat", "ПОВТ", "", "", 0, 1, "Insert", 1.0f, kEditing}},
       0.0f},
      {{{"Key J", "J", "", "Й", 7, 2, "J"},
        {"Key C", "C", "", "Ц", 6, 3, "C"},
        {"Key U", "U", "", "У", 8, 5, "U"},
        {"Key K", "K", "", "К", 7, 3, "K"},
        {"Key E", "E", "", "Е", 6, 5, "E"},
        {"Key N", "N", "", "Н", 7, 6, "N"},
        {"Key G", "G", "", "Г", 6, 7, "G"},
        {"Key [", "[", "", "Ш", 9, 3, "["},
        {"Key ]", "]", "", "Щ", 9, 5, "]"},
        {"Key Z", "Z", "", "З", 9, 2, "Z"},
        {"Key H", "H", "", "Х", 7, 0, "H"},
        {"Key :", ":", "*", "", 5, 2, "'"},
        {"Key Left", "←", "", "", 1, 0, "Left", 1.0f, kEditing},
        {"Key Home", "⌂", "", "", 2, 2, "Home", 1.0f, kEditing},
        {"Key Right", "→", "", "", 3, 1, "Right", 1.0f, kEditing},
        {"Key KT", "КТ", "", "", 0, 3, "Keypad *", 1.0f, kEditing}},
       0.0f},
      {{{"Key F", "F", "", "Ф", 6, 6, "F"},
        {"Key Y", "Y", "", "Ы", 9, 1, "Y"},
        {"Key W", "W", "", "В", 8, 7, "W"},
        {"Key A", "A", "", "А", 6, 1, "A"},
        {"Key P", "P", "", "П", 8, 0, "P"},
        {"Key R", "R", "", "Р", 8, 2, "R"},
        {"Key O", "O", "", "О", 7, 7, "O"},
        {"Key L", "L", "", "Л", 7, 4, "L"},
        {"Key D", "D", "", "Д", 6, 4, "D"},
        {"Key V", "V", "", "Ж", 8, 6, "V"},
        {"Key \\", "\\", "", "Э", 9, 4, "\\"},
        {"Key .", ".", ">", "", 5, 6, "."},
        {"Key Down Left", "↙", "", "", 3, 7, "Right Alt+Left", 1.0f, kEditing},
        {"Key Down", "↓", "", "", 3, 3, "Down", 1.0f, kEditing},
        {"Key Down Right", "↘", "", "", 3, 6, "Right Alt+Down", 1.0f, kEditing}},
       0.0f},
      {{{"Key Q", "Q", "", "Я", 8, 1, "Q"},
        {"Key ^", "¬", "", "Ч", 9, 6, "="},
        {"Key S", "S", "", "С", 8, 3, "S"},
        {"Key M", "M", "", "М", 7, 5, "M"},
        {"Key I", "I", "", "И", 7, 1, "I"},
        {"Key T", "T", "", "Т", 8, 4, "T"},
        {"Key X", "X", "", "Ь", 9, 0, "X"},
        {"Key B", "B", "", "Б", 6, 2, "B"},
        {"Key @", "@", "", "Ю", 6, 0, "`"},
        {"Key ,", ",", "<", "", 5, 4, ","},
        {"Key /", "/", "?", "", 5, 7, "/"},
        {"Key _", "ЗБ", "–", "Ъ", 9, 7, "PageUp"},
        {"Key Close Up", "↤", "", "", 2, 6, "Delete", 1.0f, kEditing},
        {"Key Backspace", "↔ РЕД", "", "", 3, 0, "Backspace", 1.0f, kEditing},
        {"Key Open Up", "↦", "", "", 2, 7, "Keypad +", 1.0f, kEditing}},
       0.0f},
      {{{"Key Shift", "ПР", "", "", -1, 0, "Left Shift, Right Shift", 1.0f, kShift},
        {"Key Capitals", "ЗАГЛ", "", "", -1, 0, "CapsLock", 1.0f, kModifier},
        {"Key Russian", "РУС", "", "", 1, 6, "PageDown", 2.0f, kModifier},
        space(4.0f),
        {"Key Latin", "ЛАТ", "", "", 1, 7, "Keypad 5", 2.0f, kModifier},
        {"Key Small", "СТР", "", "", -1, 0, "Right Alt", 1.0f, kModifier},
        {"Key Shift", "ПР", "", "", -1, 0, "", 1.0f, kShift},
        {"Key Tab", "ТАБ", "", "", 1, 1, "Tab", 1.0f, kAccent},
        {"Key Enter", "ВВОД", "", "", 1, 2, "Return", 2.0f, kAccent}},
       0.0f}};
  return kRows;
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller, KeyboardKind kind)
    : matrix_(controller, kind == KeyboardKind::Membrane ? membrane_rows() : mechanical_rows()),
      shift_key_(matrix_.key_index("Key Shift")), control_key_(matrix_.key_index("Key Ctrl")),
      alternate_key_(matrix_.key_index("Key Alternate")), capitals_key_(matrix_.key_index("Key Capitals")),
      small_key_(matrix_.key_index("Key Small")), stop_key_(matrix_.key_index("Key Stop")) {}

bool Keyboard::is_down(int key) const {
  return ((matrix_.line(static_cast<std::size_t>(key / K1801Vp014::kColumns)) >> (key % K1801Vp014::kColumns)) & 1) !=
         0;
}

void Keyboard::sample(const emu::InputFrame& input) {
  matrix_.sample(input);
  if (matrix_.pressed(capitals_key_)) {
    capitals_ = true;
  } else if (matrix_.pressed(small_key_)) {
    capitals_ = false;
  }
  const bool stop = matrix_.pressed(stop_key_);
  stop_pressed_ = stop && !stop_down_;
  stop_down_ = stop;

  const bool space_down = matrix_.line(static_cast<std::size_t>(kSpaceLine)) != 0;
  if (key_ != K1801Vp014::kNoKey && (space_ ? space_down : is_down(key_))) {
    return;
  }
  key_ = K1801Vp014::kNoKey;
  space_ = space_down;
  if (space_down) {
    key_ = kSpaceKey;
    return;
  }
  for (int key = 0; key < K1801Vp014::kLines * K1801Vp014::kColumns; ++key) {
    if (is_down(key)) {
      key_ = key;
      return;
    }
  }
}

K1801Vp014::Shifts Keyboard::shifts() const {
  return {.shift = matrix_.pressed(shift_key_) || space_,
          .control = matrix_.pressed(control_key_),
          .alternate = matrix_.pressed(alternate_key_),
          .capitals = capitals_};
}

std::map<std::string, std::string> Keyboard::bindings() {
  auto bindings = MatrixKeyboard::bindings(mechanical_rows());
  bindings.merge(MatrixKeyboard::bindings(membrane_rows()));
  return bindings;
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("bk_keyboard", 1, [&] {
    archive.sync("key", key_);
    archive.sync("space", space_);
    archive.sync("capitals", capitals_);
    archive.sync("stop_down", stop_down_);
  });
}

} // namespace vitrine::cores::bk
