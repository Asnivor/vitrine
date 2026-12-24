// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The contacts are those of the ROM's own tables (keys &0620 and &0A54, joysticks &0B54 and &0B93); the rows and legends
// are the machine's, from a photograph. No table names the MODE key: it has the contact of MSX's SELECT here, whose
// columns the machine's follow.

#include "cores/a5105/keyboard.h"

namespace vitrine::cores::a5105 {
namespace {

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

const std::vector<MatrixRow>& rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key F1", "PF1", "", "", 7, 1, "Keypad 1", 1.0f, kModifier},
        {"Key Home", "↖", "", "", 8, 1, "Home", 1.0f, kModifier},
        {"Key 1", "1", "!", "", 0, 1, "1"},
        {"Key 2", "2", "\"", "", 0, 2, "2"},
        {"Key 3", "3", "\\", "", 0, 3, "3"},
        {"Key 4", "4", "$", "", 0, 4, "4"},
        {"Key 5", "5", "%", "", 0, 5, "5"},
        {"Key 6", "6", "&", "", 0, 6, "6"},
        {"Key 7", "7", "/", "", 0, 7, "7"},
        {"Key 8", "8", "(", "", 1, 0, "8"},
        {"Key 9", "9", ")", "", 1, 1, "9"},
        {"Key 0", "0", "=", "", 0, 0, "0"},
        {"Key ß", "ß", "?", "", 2, 1, "-"},
        {"Key #", "#", "^", "", 1, 7, "\\"},
        {"Key '", "'", "`", "", 2, 0, "="}},
       0.0f},
      {{{"Key F2", "PF2", "", "", 7, 0, "Keypad 2", 1.0f, kModifier},
        {"Key Ctrl", "CTRL", "", "", 6, 2, "Left Ctrl, Right Ctrl", 1.5f, kShift},
        {"Key Q", "Q", "", "", 4, 6, "Q"},
        {"Key W", "W", "", "", 5, 4, "W"},
        {"Key E", "E", "", "", 3, 2, "E"},
        {"Key R", "R", "", "", 4, 7, "R"},
        {"Key T", "T", "", "", 5, 1, "T"},
        {"Key Z", "Z", "", "", 5, 7, "Z"},
        {"Key U", "U", "", "", 5, 2, "U"},
        {"Key I", "I", "", "", 3, 6, "I"},
        {"Key O", "O", "", "", 4, 4, "O"},
        {"Key P", "P", "", "", 4, 5, "P"},
        {"Key Ü", "Ü", "", "", 1, 6, "["},
        {"Key <", "<", ">", "", 1, 2, "]"}},
       0.0f},
      {{{"Key F3", "PF3", "", "", 6, 7, "Keypad 3", 1.0f, kModifier},
        {"Key Caps Lock", "CAPS\nLOCK", "", "", 6, 3, "Caps Lock", 1.75f, kModifier},
        {"Key A", "A", "", "", 2, 6, "A"},
        {"Key S", "S", "", "", 5, 0, "S"},
        {"Key D", "D", "", "", 3, 1, "D"},
        {"Key F", "F", "", "", 3, 3, "F"},
        {"Key G", "G", "", "", 3, 4, "G"},
        {"Key H", "H", "", "", 3, 5, "H"},
        {"Key J", "J", "", "", 3, 7, "J"},
        {"Key K", "K", "", "", 4, 0, "K"},
        {"Key L", "L", "", "", 4, 1, "L"},
        {"Key Ö", "Ö", "", "", 1, 4, ";"},
        {"Key Ä", "Ä", "", "", 1, 5, "'"},
        {"Key +", "+", "*", "", 1, 3, "`"},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key Stop", "STOP", "", "", 7, 4, "End", 1.0f, kModifier},
        {"Key Up", "↑", "", "", 8, 5, "Up", 1.0f, kModifier}},
       0.0f},
      {{{"Key F4", "PF4", "", "", 6, 6, "Keypad 4", 1.0f, kModifier},
        {"Key Escape", "ESC", "", "", 6, 1, "Keypad .", 1.0f, kModifier},
        {"Key Shift", "SHIFT", "", "", 6, 0, "Left Shift, Right Shift", 1.25f, kShift},
        {"Key Y", "Y", "", "", 5, 6, "Y"},
        {"Key X", "X", "", "", 5, 5, "X"},
        {"Key C", "C", "", "", 3, 0, "C"},
        {"Key V", "V", "", "", 5, 3, "V"},
        {"Key B", "B", "", "", 2, 7, "B"},
        {"Key N", "N", "", "", 4, 3, "N"},
        {"Key M", "M", "", "", 4, 2, "M"},
        {"Key ,", ",", ";", "", 2, 2, ","},
        {"Key .", ".", ":", "", 2, 3, "."},
        {"Key -", "-", "_", "", 2, 4, "/"},
        {"Key Shift", "SHIFT", "", "", 6, 0, "Left Shift, Right Shift", 1.25f, kShift},
        {"Key Left", "←", "", "", 8, 4, "Left", 1.0f, kModifier},
        {"Key Down", "↓", "", "", 8, 6, "Down", 1.0f, kModifier},
        {"Key Right", "→", "", "", 8, 7, "Right", 1.0f, kModifier}},
       0.0f},
      {{{"Key F5", "PF5", "", "", 6, 5, "Keypad 5", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 1.0f},
        {"Key Graph", "GRAPH", "", "", 7, 2, "Left Alt", 1.25f, kShift},
        {"Key Alt", "ALT", "", "", 6, 4, "Right Alt", 1.25f, kShift},
        {"Key Space", "", "", "", 8, 0, "Space", 6.0f, kPlain},
        {"Key Insert", "INS", "", "", 8, 2, "Insert", 1.0f, kModifier},
        {"Key Mode", "MODE", "", "", 7, 6, "PageUp", 1.0f, kModifier},
        {"Key Delete", "DEL", "", "", 8, 3, "Delete, Backspace", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 0.25f},
        {"Key Enter", "ENTER", "", "", 7, 7, "Return", 3.0f, kModifier}},
       0.0f}};
  return kRows;
}

constexpr std::array<const char*, 6> kContactNames = {"Up", "Down", "Right", "Left", "Fire", "Fire 2"};
constexpr std::array<const char*, 6> kFirstHost = {"Pad1 Up",   "Pad1 Down", "Pad1 Right",
                                                    "Pad1 Left", "Pad1 A",    "Pad1 B"};
constexpr std::array<const char*, 6> kSecondHost = {"Pad2 Up",   "Pad2 Down", "Pad2 Right",
                                                     "Pad2 Left", "Pad2 A",    "Pad2 B"};
constexpr std::size_t kStickContacts = 4;
// The two buttons' lines, of each joystick.
constexpr std::array<std::array<int, 2>, Keyboard::kJoysticks> kButtonBits = {{{5, 4}, {7, 6}}};

std::string control_name(std::size_t joystick, std::size_t contact) {
  return "P" + std::to_string(joystick + 1) + " " + kContactNames[contact];
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller) : matrix_(controller, rows()) {
  for (std::size_t joystick = 0; joystick < kJoysticks; ++joystick) {
    for (std::size_t contact = 0; contact < kContacts; ++contact) {
      buttons_[joystick][contact] =
          controller.add_button(control_name(joystick, contact), "Joystick " + std::to_string(joystick + 1));
    }
  }
}

void Keyboard::sample(const emu::InputFrame& input) {
  matrix_.sample(input);
  for (std::size_t joystick = 0; joystick < kJoysticks; ++joystick) {
    int closed = 0;
    for (std::size_t contact = 0; contact < kContacts; ++contact) {
      closed |= input.pressed(buttons_[joystick][contact]) ? 1 << contact : 0;
    }
    closed_[joystick] = static_cast<std::uint8_t>(closed);
  }
}

std::uint8_t Keyboard::column(std::size_t index) const {
  constexpr std::size_t kColumns = 9;
  return static_cast<std::uint8_t>(~(index < kColumns ? matrix_.line(index) : 0));
}

std::uint8_t Keyboard::joystick(std::size_t index) const {
  int closed = closed_[index] & ((1 << kStickContacts) - 1);
  for (std::size_t joystick = 0; joystick < kJoysticks; ++joystick) {
    for (std::size_t button = 0; button < kButtonBits[joystick].size(); ++button) {
      if (((closed_[joystick] >> (kStickContacts + button)) & 1) != 0) {
        closed |= 1 << kButtonBits[joystick][button];
      }
    }
  }
  return static_cast<std::uint8_t>(~closed);
}

std::map<std::string, std::string> Keyboard::bindings() {
  auto bindings = MatrixKeyboard::bindings(rows());
  for (std::size_t contact = 0; contact < kContacts; ++contact) {
    bindings[control_name(0, contact)] = kFirstHost[contact];
    bindings[control_name(1, contact)] = kSecondHost[contact];
  }
  return bindings;
}

} // namespace vitrine::cores::a5105
