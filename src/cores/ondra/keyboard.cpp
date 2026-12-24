// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The contacts are those of the monitor's own tables (&043C in Tesla's ROM), the joystick's included; the rows and
// legends are the machine's, from a photograph.

#include "cores/ondra/keyboard.h"

namespace vitrine::cores::ondra {
namespace {

constexpr std::size_t kJoystickLine = 9;
constexpr int kContacts = 0x1F;

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kAccent = MatrixKey::kAccent;
constexpr auto kShift = MatrixKey::kShift;

const std::vector<MatrixRow>& rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key Q", "Q", "!", "1", 0, 4, "Q"},
        {"Key W", "W", "\"", "2", 0, 2, "W"},
        {"Key E", "E", "#", "3", 0, 1, "E"},
        {"Key R", "R", "$", "4", 0, 0, "R"},
        {"Key T", "T", "%", "5", 0, 3, "T"},
        {"Key Y", "Y", "&", "6", 6, 3, "Y"},
        {"Key U", "U", "'", "7", 6, 0, "U"},
        {"Key I", "I", "(", "8", 6, 1, "I"},
        {"Key O", "O", ")", "9", 6, 2, "O"},
        {"Key P", "P", "@", "0", 6, 4, "P"}}},
      {{{"Key A", "A", "-", "", 1, 4, "A"},
        {"Key S", "S", "+", "", 1, 2, "S"},
        {"Key D", "D", "=", "", 1, 1, "D"},
        {"Key F", "F", "↑", "", 1, 0, "F"},
        {"Key G", "G", "_", "", 1, 3, "G"},
        {"Key H", "H", "<", "", 5, 3, "H"},
        {"Key J", "J", ">", "", 5, 0, "J"},
        {"Key K", "K", "[", "", 5, 1, "K"},
        {"Key L", "L", "]", "", 5, 2, "L"},
        {"Key Enter", "↵", "", "", 5, 4, "Return", 1.0f, kAccent}},
       0.25f},
      {{{"Key Shift", "▲▼", "", "", 4, 4, "Left Shift, Right Shift", 1.0f, kShift},
        {"Key Z", "Z", "*", "", 2, 2, "Z"},
        {"Key X", "X", "/", "", 2, 1, "X"},
        {"Key C", "C", ":", "", 2, 0, "C"},
        {"Key V", "V", ";", "", 2, 3, "V"},
        {"Key B", "B", "?", "", 7, 3, "B"},
        {"Key N", "N", ",", "", 7, 0, "N"},
        {"Key M", "M", ".", "", 7, 1, "M"},
        {"Key Up", "↑", "", "", 7, 2, "Up", 1.0f, kAccent},
        {"Key Ctrl", "CTRL", "", "", 7, 4, "Left Ctrl, Right Ctrl", 1.0f, kShift}},
       0.0f},
      {{{"Key Symbols", "!\"#", "", "", 2, 4, "Left Alt", 1.0f, kShift},
        {"Key CS", "ČS", "", "", 4, 2, "Right Alt", 1.0f, kShift},
        {"Key Numbers", "0–9", "", "", 4, 1, "Tab", 1.0f, kShift},
        {"Key Space", "", "", "", 3, 0, "Space", 4.0f, kPlain},
        {"Key Left", "←", "", "", 8, 1, "Left, Backspace", 1.0f, kAccent},
        {"Key Down", "↓", "", "", 8, 2, "Down", 1.0f, kAccent},
        {"Key Right", "→", "", "", 8, 4, "Right", 1.0f, kAccent}},
       0.0f}};
  return kRows;
}

struct JoystickContact {
  const char* control;
  const char* host;
};
constexpr std::array<JoystickContact, 5> kJoystick = {{
    {"P1 Right", "Keypad 6, Pad1 Right"},
    {"P1 Left", "Keypad 4, Pad1 Left"},
    {"P1 Up", "Keypad 8, Pad1 Up"},
    {"P1 Down", "Keypad 2, Pad1 Down"},
    {"P1 Fire", "Keypad 0, Pad1 A"},
}};
constexpr const char* kInterruptControl = "NMI";

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller) : matrix_(controller, rows()) {
  for (std::size_t bit = 0; bit < kJoystick.size(); ++bit) {
    joystick_buttons_[bit] = controller.add_button(kJoystick[bit].control, "Joystick");
  }
  interrupt_button_ = controller.add_button(kInterruptControl, "Power");
}

void Keyboard::sample(const emu::InputFrame& input) {
  matrix_.sample(input);
  joystick_ = 0;
  for (std::size_t bit = 0; bit < joystick_buttons_.size(); ++bit) {
    if (input.pressed(joystick_buttons_[bit])) {
      joystick_ = static_cast<std::uint8_t>(joystick_ | (1 << bit));
    }
  }
  interrupt_down_ = input.pressed(interrupt_button_);
}

std::uint8_t Keyboard::line(std::size_t index) const {
  const std::uint32_t closed = index == kJoystickLine ? joystick_ : matrix_.line(index);
  return static_cast<std::uint8_t>(~closed & kContacts);
}

std::map<std::string, std::string> Keyboard::bindings() {
  auto bindings = MatrixKeyboard::bindings(rows());
  for (const JoystickContact& contact : kJoystick) {
    bindings[contact.control] = contact.host;
  }
  return bindings;
}

} // namespace vitrine::cores::ondra
