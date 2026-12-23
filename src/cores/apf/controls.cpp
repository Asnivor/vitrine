// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The contacts and the keys' legends follow MAME's src/mame/apf/apf.cpp (BSD-3-Clause, Robbbert).

#include "cores/apf/controls.h"

namespace vitrine::cores::apf {
namespace {

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;
constexpr auto kShift = MatrixKey::kShift;

constexpr std::size_t kStickRow = 1;
constexpr std::size_t kPadRows = 4;
constexpr std::size_t kKeyRows = 7;

MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width, kPlain}; }

// Player 1 has the right hand controller, on bits 0-3 of the port, and player 2 the left, on bits 4-7.
std::vector<MatrixRow> keypad_rows() {
  return {
      {{{"P2 7", "7", "", "", 0, 7}, {"P2 8", "8", "", "", 3, 7}, {"P2 9", "9", "", "", 2, 7},
        {"P2 0", "0", "", "", 0, 5}, gap(1.5f),
        {"P1 7", "7", "", "", 0, 3, "Keypad 7"}, {"P1 8", "8", "", "", 3, 3, "Keypad 8"},
        {"P1 9", "9", "", "", 2, 3, "Keypad 9"}, {"P1 0", "0", "", "", 0, 1, "Keypad 0"}}},
      {{{"P2 4", "4", "", "", 0, 6}, {"P2 5", "5", "", "", 3, 6}, {"P2 6", "6", "", "", 2, 6},
        {"P2 Clear", "CL", "", "", 2, 5, "", 1.0f, kModifier}, gap(1.5f),
        {"P1 4", "4", "", "", 0, 2, "Keypad 4"}, {"P1 5", "5", "", "", 3, 2, "Keypad 5"},
        {"P1 6", "6", "", "", 2, 2, "Keypad 6"},
        {"P1 Clear", "CL", "", "", 2, 1, "Keypad ., Pad1 B", 1.0f, kModifier}}},
      {{{"P2 1", "1", "", "", 0, 4}, {"P2 2", "2", "", "", 3, 4}, {"P2 3", "3", "", "", 2, 4},
        {"P2 Enter", "EN", "", "", 3, 5, "Pad2 A", 1.0f, kAccent}, gap(1.5f),
        {"P1 1", "1", "", "", 0, 0, "Keypad 1"}, {"P1 2", "2", "", "", 3, 0, "Keypad 2"},
        {"P1 3", "3", "", "", 2, 0, "Keypad 3"},
        {"P1 Enter", "EN", "", "", 3, 1, "Keypad Enter, Pad1 A", 1.0f, kAccent}}},
  };
}

// The keyboard is a teletype's. `word`: the BASIC statement printed on the key.
std::vector<MatrixRow> keyboard_rows() {
  return {
      {{{"Key 1", "1", "!", "GOSUB", 0, 5, "1"}, {"Key 2", "2", "\"", "LET", 0, 3, "2"},
        {"Key 3", "3", "#", "DATA", 1, 3, "3"}, {"Key 4", "4", "$", "INPUT", 1, 5, "4"},
        {"Key 5", "5", "%", "DIM", 2, 5, "5"}, {"Key 6", "6", "&", "FOR", 2, 3, "6"},
        {"Key 7", "7", "'", "RETURN", 3, 3, "7"}, {"Key 8", "8", "(", "THEN", 3, 5, "8"},
        {"Key 9", "9", ")", "ON", 4, 5, "9"}, {"Key 0", "0", "", "GOTO", 4, 3, "0"},
        {"Key :", ":", "*", "", 5, 1, "'"}, {"Key -", "-", "=", "RESTORE", 5, 5, "-, ="},
        {"Key Here Is", "HERE IS", "", "", 6, 5, "Home", 1.25f, kModifier}},
       0.75f},
      {{{"Key Esc", "ESC", "", "", 6, 1, "Tab", 1.0f, kModifier}, {"Key Q", "Q", "", "IF", 0, 2, "Q"},
        {"Key W", "W", "", "STEP", 0, 6, "W"}, {"Key E", "E", "", "STOP", 1, 6, "E"},
        {"Key R", "R", "", "READ", 1, 2, "R"}, {"Key T", "T", "", "NEXT", 2, 2, "T"},
        {"Key Y", "Y", "", "PRINT", 2, 6, "Y"}, {"Key U", "U", "", "END", 3, 6, "U"},
        {"Key I", "I", "", "LIST", 3, 2, "I"}, {"Key O", "O", "_", "REM", 4, 2, "O"},
        {"Key P", "P", "@", "USING", 4, 6, "P"},
        {"Key Line Feed", "LINE FEED", "", "", 5, 6, "Insert", 1.0f, kModifier},
        {"Key Return", "RETURN", "", "", 5, 2, "Return", 1.75f, kModifier}},
       0.25f},
      {{{"Key Ctrl", "CTRL", "", "", 6, 2, "Left Ctrl, Right Ctrl", 1.0f, kShift}, {"Key A", "A", "", "", 0, 4, "A"},
        {"Key S", "S", "", "", 0, 7, "S"}, {"Key D", "D", "", "", 1, 7, "D"}, {"Key F", "F", "", "", 1, 4, "F"},
        {"Key G", "G", "", "", 2, 4, "G"}, {"Key H", "H", "", "", 2, 7, "H"}, {"Key J", "J", "", "", 3, 7, "J"},
        {"Key K", "K", "[", "", 3, 4, "K"}, {"Key L", "L", "\\", "", 4, 4, "L"}, {"Key ;", ";", "+", "", 4, 7, ";"},
        {"Key Rubout", "RUB OUT", "", "", 5, 7, "Backspace", 1.0f, kModifier},
        {"Key Rept", "REPT", "", "", 6, 3, "PageDown", 1.0f, kModifier},
        {"Key Break", "BREAK", "", "", 6, 4, "End", 1.0f, kModifier}},
       0.5f},
      {{{"Key Shift", "SHIFT", "", "", 6, 0, "Left Shift, Right Shift", 1.5f, kShift}, {"Key Z", "Z", "", "", 0, 1, "Z"},
        {"Key X", "X", "", "", 0, 0, "X"}, {"Key C", "C", "", "", 1, 0, "C"}, {"Key V", "V", "", "", 1, 1, "V"},
        {"Key B", "B", "", "", 2, 1, "B"}, {"Key N", "N", "^", "", 2, 0, "N"}, {"Key M", "M", "]", "", 3, 0, "M"},
        {"Key ,", ",", "<", "", 3, 1, ","}, {"Key .", ".", ">", "", 4, 1, "."}, {"Key /", "/", "?", "", 4, 0, "/"},
        {"Key Shift", "SHIFT", "", "", 6, 0, "", 1.5f, kShift}},
       0.75f},
      {{{"Key Space", "", "", "", 5, 0, "Space", 8.0f}}, 3.0f}};
}

} // namespace

Controls::Controls(emu::ControllerDefinition& controller, bool has_keyboard) : keypads_(controller, keypad_rows()) {
  constexpr std::array<const char*, kDirections> kNames = {"Down", "Right", "Up", "Left"};
  for (std::size_t player = 0; player < kPlayers; ++player) {
    const std::string number = std::to_string(player + 1);
    for (std::size_t direction = 0; direction < kDirections; ++direction) {
      stick_buttons_[player][direction] =
          controller.add_button("P" + number + " " + kNames[direction], "Hand controller " + number);
    }
  }
  if (has_keyboard) {
    keyboard_.emplace(controller, keyboard_rows());
  }
}

void Controls::sample(const emu::InputFrame& input) {
  keypads_.sample(input);
  int contacts = 0;
  for (std::size_t player = 0; player < kPlayers; ++player) {
    for (std::size_t direction = 0; direction < kDirections; ++direction) {
      const bool made = input.pressed(stick_buttons_[player][direction]);
      contacts |= made ? 1 << (player * kDirections + direction) : 0;
    }
  }
  sticks_ = static_cast<std::uint8_t>(contacts);
  if (keyboard_) {
    keyboard_->sample(input);
  }
}

std::uint8_t Controls::pads(std::uint8_t selected) const {
  std::uint32_t contacts = 0;
  for (std::size_t row = 0; row < kPadRows; ++row) {
    if (((selected >> row) & 1) == 0) {
      contacts |= row == kStickRow ? sticks_ : keypads_.line(row);
    }
  }
  return static_cast<std::uint8_t>(~contacts);
}

std::uint8_t Controls::keyboard(std::size_t row) const {
  return keyboard_ && row < kKeyRows ? static_cast<std::uint8_t>(~keyboard_->line(row)) : std::uint8_t{0xFF};
}

std::vector<emu::KeyboardRow> Controls::layout() const { return keyboard_ ? keyboard_->layout() : keypads_.layout(); }

std::map<std::string, std::string> Controls::bindings() {
  auto out = MatrixKeyboard::bindings(keypad_rows());
  out.merge(MatrixKeyboard::bindings(keyboard_rows()));
  out["P1 Up"] = "Up, Pad1 Up, Pad1 LStickUp";
  out["P1 Down"] = "Down, Pad1 Down, Pad1 LStickDown";
  out["P1 Left"] = "Left, Pad1 Left, Pad1 LStickLeft";
  out["P1 Right"] = "Right, Pad1 Right, Pad1 LStickRight";
  out["P2 Up"] = "Pad2 Up, Pad2 LStickUp";
  out["P2 Down"] = "Pad2 Down, Pad2 LStickDown";
  out["P2 Left"] = "Pad2 Left, Pad2 LStickLeft";
  out["P2 Right"] = "Pad2 Right, Pad2 LStickRight";
  return out;
}

} // namespace vitrine::cores::apf
