// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The codes are MAME's (src/mame/ussr/agatkeyb.cpp, BSD-3-Clause, Sergey Svishchev), the rows a photograph's of an
// Agat-9. The keys К1 to К9 above them are left out: nothing says what they send.

#include "cores/agat/keyboard.h"

namespace vitrine::cores::agat {
namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;
constexpr auto kShift = MatrixKey::kShift;
constexpr int kNoLine = -1; // it sends no code

MatrixKey gap(float width) { return {"", "", "", "", kNoLine, 0, "", width}; }

// A key's line and bit are its code's high and low digits.
const std::vector<MatrixRow>& rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key ;", ";", "+", "", 3, 11, "`"},
        {"Key 1", "1", "!", "", 3, 1, "1"},
        {"Key 2", "2", "\"", "", 3, 2, "2"},
        {"Key 3", "3", "#", "", 3, 3, "3"},
        {"Key 4", "4", "¤", "", 3, 4, "4"},
        {"Key 5", "5", "%", "", 3, 5, "5"},
        {"Key 6", "6", "&", "", 3, 6, "6"},
        {"Key 7", "7", "'", "", 3, 7, "7"},
        {"Key 8", "8", "(", "", 3, 8, "8"},
        {"Key 9", "9", ")", "", 3, 9, "9"},
        {"Key 0", "0", "", "", 3, 0, "0"},
        {"Key -", "-", "=", "", 2, 13, "-"},
        {"Key Esc", "РЕД", "", "", 1, 11, "Escape", 1.4f, kModifier},
        gap(0.6f),
        {"Key Pad 1", "1", "", "", 1, 0, "Keypad 7"},
        {"Key Pad 2", "2", "", "", 1, 1, "Keypad 8"},
        {"Key Pad 3", "3", "", "", 1, 2, "Keypad 9"},
        gap(0.3f),
        {"Key Reset", "СБР", "", "", kNoLine, 0, "Pause", 1.0f, kAccent}},
       0.5f},
      {{{"Key J", "J", "", "Й", 4, 10, "J"},
        {"Key C", "C", "", "Ц", 4, 3, "C"},
        {"Key U", "U", "", "У", 5, 5, "U"},
        {"Key K", "K", "", "К", 4, 11, "K"},
        {"Key E", "E", "", "Е", 4, 5, "E"},
        {"Key N", "N", "", "Н", 4, 14, "N"},
        {"Key G", "G", "", "Г", 4, 7, "G"},
        {"Key [", "[", "", "Ш", 5, 11, "["},
        {"Key ]", "]", "", "Щ", 5, 13, "]"},
        {"Key Z", "Z", "", "З", 5, 10, "Z"},
        {"Key H", "H", "", "Х", 4, 8, "H"},
        {"Key :", ":", "*", "", 3, 10, ";"},
        {"Key Enter", "↵", "", "", 0, 13, "Return, Keypad Enter", 1.4f, kModifier},
        gap(0.6f),
        {"Key Pad 4", "4", "", "", 1, 3, "Keypad 4"},
        {"Key Pad 5", "5", "", "", 1, 4, "Keypad 5"},
        {"Key Pad 6", "6", "", "", 1, 12, "Keypad 6"}},
       0.5f},
      {{{"Key Ctrl", "УПР", "", "", kNoLine, 0, "Left Ctrl, Right Ctrl", 1.0f, kModifier | MatrixKey::kSticky},
        {"Key F", "F", "", "Ф", 4, 6, "F"},
        {"Key Y", "Y", "", "Ы", 5, 9, "Y"},
        {"Key W", "W", "", "В", 5, 7, "W"},
        {"Key A", "A", "", "А", 4, 1, "A"},
        {"Key P", "P", "", "П", 5, 0, "P"},
        {"Key R", "R", "", "Р", 5, 2, "R"},
        {"Key O", "O", "", "О", 4, 15, "O"},
        {"Key L", "L", "", "Л", 4, 12, "L"},
        {"Key D", "D", "", "Д", 4, 4, "D"},
        {"Key V", "V", "", "Ж", 5, 6, "V"},
        {"Key \\", "\\", "", "Э", 5, 12, "\\"},
        {"Key .", ".", ">", "", 2, 14, "."},
        {"Key /", "/", "?", "", 2, 15, "/"},
        gap(0.5f),
        {"Key Pad 7", "7", "", "", 1, 13, "Keypad 1"},
        {"Key Pad 8", "8", "", "", 1, 14, "Keypad 2"},
        {"Key Pad 9", "9", "", "", 1, 15, "Keypad 3"}},
       0.0f},
      {{{"Key Rus", "РУС", "", "", kNoLine, 0, "Left Alt", 1.0f, kModifier},
        {"Key Lat", "ЛАТ", "", "", kNoLine, 0, "CapsLock", 1.0f, kModifier},
        {"Key Q", "Q", "", "Я", 5, 1, "Q"},
        {"Key ^", "^", "", "Ч", 5, 14, "End"},
        {"Key S", "S", "", "С", 5, 3, "S"},
        {"Key M", "M", "", "М", 4, 13, "M"},
        {"Key I", "I", "", "И", 4, 9, "I"},
        {"Key T", "T", "", "Т", 5, 4, "T"},
        {"Key X", "X", "", "Ь", 5, 8, "X"},
        {"Key B", "B", "", "Б", 4, 2, "B"},
        {"Key @", "@", "", "Ю", 4, 0, "'"},
        {"Key ,", ",", "<", "", 2, 12, ","},
        {"Key _", "_", "", "Ъ", 5, 15, "="},
        {"Key Up", "↑", "", "", 1, 9, "Up", 1.0f, kModifier},
        gap(0.5f),
        {"Key Pad 0", "0", "", "", 0, 1, "Keypad 0"},
        {"Key Pad .", ".", "", "", 0, 2, "Keypad ."},
        {"Key Pad =", "=", "", "", 0, 3, "Keypad Plus"}},
       0.0f},
      {{{"Key Left Shift", "↕", "", "", kNoLine, 0, "Left Shift", 1.7f, kShift},
        {"Key Repeat", "ПВТ", "", "", kNoLine, 0, "Right Alt", 1.0f, kModifier | MatrixKey::kSticky},
        {"Key Space", "", "", "", 2, 0, "Space", 6.6f},
        {"Key Right Shift", "↕", "", "", kNoLine, 0, "Right Shift", 1.7f, kShift},
        {"Key Left", "←", "", "", 0, 8, "Left, Backspace", 1.0f, kModifier},
        {"Key Down", "↓", "", "", 1, 10, "Down", 1.0f, kModifier},
        {"Key Right", "→", "", "", 1, 5, "Right", 1.0f, kModifier},
        gap(0.5f),
        {"Key F1", "F1", "", "", 0, 4, "Keypad /"},
        {"Key F2", "F2", "", "", 0, 5, "Keypad *"},
        {"Key F3", "F3", "", "", 0, 6, "Keypad -"}},
       0.0f}};
  return kRows;
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller)
    : matrix_(controller, rows()), shift_(matrix_.key_index("Key Left Shift")),
      right_shift_(matrix_.key_index("Key Right Shift")), control_(matrix_.key_index("Key Ctrl")),
      repeat_(matrix_.key_index("Key Repeat")), russian_key_(matrix_.key_index("Key Rus")),
      latin_key_(matrix_.key_index("Key Lat")), reset_key_(matrix_.key_index("Key Reset")) {}

void Keyboard::reset() {
  held_ = 0;
  russian_ = false;
}

void Keyboard::sample(const emu::InputFrame& input) {
  matrix_.sample(input);
  code_.reset();
  if (matrix_.pressed(russian_key_)) {
    russian_ = true;
  } else if (matrix_.pressed(latin_key_)) {
    russian_ = false;
  }
  reset_pressed_ = matrix_.pressed(control_) && matrix_.pressed(reset_key_);

  constexpr int kColumns = 16;
  bool held = false;
  for (std::size_t line = 0; line < kLines; ++line) {
    const std::uint32_t down = matrix_.line(line);
    const std::uint32_t fresh = down & ~before_[line];
    before_[line] = down;
    for (int column = 0; column < kColumns; ++column) {
      const auto code = static_cast<std::uint8_t>(line * kColumns + static_cast<std::size_t>(column));
      if (((fresh >> column) & 1) != 0) {
        held_ = code;
        code_ = shifted(code);
        held = true;
      } else if (code == held_ && ((down >> column) & 1) != 0) {
        held = true;
      }
    }
  }
  if (!held) {
    held_ = 0;
  }
  // It repeats 40 times a second, near enough a frame.
  if (held_ != 0 && matrix_.pressed(repeat_)) {
    code_ = shifted(held_);
  }
}

std::uint8_t Keyboard::shifted(std::uint8_t code) const {
  constexpr std::uint8_t kFirstCharacter = 0x20;
  constexpr std::uint8_t kFirstLetter = 0x40;
  if (code <= kFirstCharacter) {
    return code;
  }
  if (matrix_.pressed(shift_) || matrix_.pressed(right_shift_)) {
    return static_cast<std::uint8_t>(code ^ (code < kFirstLetter ? 0x10 : 0x20));
  }
  return static_cast<std::uint8_t>(matrix_.pressed(control_) ? code & 0x1F : code);
}

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(rows()); }

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("agat_keyboard", 1, [&] {
    archive.sync_array("before", std::span(before_));
    archive.sync("held", held_);
    archive.sync("russian", russian_);
  });
}

} // namespace vitrine::cores::agat
