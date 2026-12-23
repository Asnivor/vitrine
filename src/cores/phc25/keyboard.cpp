// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The contacts are documented by MAME's PHC-25 driver (src/mame/sanyo/phc25.cpp, BSD-3-Clause, Curt Coder, Robbbert);
// the rows and legends are the machine's, from photographs.

#include "cores/phc25/keyboard.h"

#include <cstddef>

namespace vitrine::cores::phc25 {
namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

constexpr std::array<const char*, 5> kStickContacts = {"Up", "Down", "Left", "Right", "Fire"};

std::string stick_control(std::size_t stick, std::size_t contact) {
  return "P" + std::to_string(stick + 1) + " " + kStickContacts[contact];
}

MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

std::vector<MatrixRow> rows(bool kana) {
  return {{{{"Key F1", "F1", "", "", 7, 4, "Home", 1.5f, kModifier},
            {"Key F2", "F2", "", "", 6, 4, "Delete", 1.5f, kModifier},
            {"Key F3", "F3", "", "", 4, 4, "PageUp", 1.5f, kModifier},
            {"Key F4", "F4", "", "", 5, 4, "PageDown", 1.5f, kModifier},
            gap(3.5f),
            {"Key Left", "←", "", "", 2, 4, "Left", 1.0f, kModifier},
            {"Key Right", "→", "", "", 3, 4, "Right", 1.0f, kModifier},
            {"Key Up", "↑", "", "", 0, 4, "Up", 1.0f, kModifier},
            {"Key Down", "↓", "", "", 1, 4, "Down", 1.0f, kModifier}},
           0.5f},
          {{{"Key Esc", "ESC", "", "", 1, 0, "End", 1.0f, kModifier},
            {"Key 1", "1", "!", "", 0, 0, "1"},
            {"Key 2", "2", "\"", "", 3, 0, "2"},
            {"Key 3", "3", "#", "", 2, 0, "3"},
            {"Key 4", "4", "$", "", 5, 0, "4"},
            {"Key 5", "5", "%", "", 4, 0, "5"},
            {"Key 6", "6", "&", "", 6, 0, "6"},
            {"Key 7", "7", "'", "", 7, 0, "7"},
            {"Key 8", "8", "(", "", 7, 5, "8"},
            {"Key 9", "9", ")", "", 6, 5, "9"},
            {"Key 0", "0", "", "", 4, 5, "0"},
            {"Key -", "-", "=", "", 5, 5, "-"},
            {"Key ^", "^", "~", "", 2, 5, "="},
            {"Key \\", "\\", "|", "", 3, 5, "`"},
            {"Key Ins Del", "INS DEL", "", "", 0, 5, "Backspace", 1.0f, kModifier}}},
          {{{"Key Graph", "GRAPH", "", "", 8, 1, "Left Alt, Right Alt", 1.5f, kShift},
            {"Key Q", "Q", "", "", 1, 1, "Q"},
            {"Key W", "W", "", "", 0, 1, "W"},
            {"Key E", "E", "", "", 3, 1, "E"},
            {"Key R", "R", "", "", 2, 1, "R"},
            {"Key T", "T", "", "", 5, 1, "T"},
            {"Key Y", "Y", "", "", 4, 1, "Y"},
            {"Key U", "U", "", "", 6, 1, "U"},
            {"Key I", "I", "", "", 7, 1, "I"},
            {"Key O", "O", "", "", 6, 6, "O"},
            {"Key P", "P", "", "", 4, 6, "P"},
            {"Key @", "@", "", "", 5, 6, "["},
            {"Key [", "[", "", "", 2, 6, "]"},
            {"Key Return", "RETURN", "", "", 1, 5, "Return", 1.5f, kModifier}}},
          {{{"Key Ctrl", "CTRL", "", "", 8, 3, "Left Ctrl, Right Ctrl", 1.75f, kShift},
            {"Key A", "A", "", "", 1, 2, "A"},
            {"Key S", "S", "", "", 0, 2, "S"},
            {"Key D", "D", "", "", 3, 2, "D"},
            {"Key F", "F", "", "", 2, 2, "F"},
            {"Key G", "G", "", "", 5, 2, "G"},
            {"Key H", "H", "", "", 4, 2, "H"},
            {"Key J", "J", "", "", 6, 2, "J"},
            {"Key K", "K", "", "", 7, 2, "K"},
            {"Key L", "L", "", "", 7, 6, "L"},
            {"Key ;", ";", "+", "", 1, 6, ";"},
            {"Key :", ":", "*", "", 0, 6, "'"},
            {"Key ]", "]", "", "", 3, 6, "\\"},
            {"Key Lock", kana ? "カナ" : "LOCK", "", "", 8, 5, "CapsLock", 1.25f, kModifier}}},
          {{{"Key Shift", "SHIFT", "", "", 8, 2, "Left Shift, Right Shift", 2.25f, kShift},
            {"Key Z", "Z", "", "", 1, 3, "Z"},
            {"Key X", "X", "", "", 0, 3, "X"},
            {"Key C", "C", "", "", 3, 3, "C"},
            {"Key V", "V", "", "", 2, 3, "V"},
            {"Key B", "B", "", "", 5, 3, "B"},
            {"Key N", "N", "", "", 4, 3, "N"},
            {"Key M", "M", "", "", 6, 3, "M"},
            {"Key ,", ",", "<", "", 7, 3, ","},
            {"Key .", ".", ">", "", 7, 7, "."},
            {"Key /", "/", "?", "", 1, 7, "/"},
            {"Key Blank", "", "", "", 0, 7, "Insert"},
            {"Key Shift", "SHIFT", "", "", 8, 2, "", 1.75f, kShift}}},
          {{{"Key Space", "", "", "", 3, 7, "Space", 8.0f}}, 3.0f}};
}

} // namespace

Controls::Controls(emu::ControllerDefinition& controller, bool kana, bool joysticks)
    : keyboard_(controller, rows(kana)), has_joysticks_(joysticks) {
  if (!has_joysticks_) {
    return;
  }
  for (std::size_t index = 0; index < buttons_.size(); ++index) {
    buttons_[index] = controller.add_button(stick_control(index / kContacts, index % kContacts), "Joystick");
  }
}

void Controls::sample(const emu::InputFrame& input) {
  keyboard_.sample(input);
  joysticks_ = {0xFF, 0xFF};
  if (!has_joysticks_) {
    return;
  }
  for (std::size_t index = 0; index < buttons_.size(); ++index) {
    if (input.pressed(buttons_[index])) {
      auto& stick = joysticks_[index / kContacts];
      stick = static_cast<std::uint8_t>(stick & ~(1 << (index % kContacts)));
    }
  }
}

std::map<std::string, std::string> Controls::bindings() {
  constexpr std::array<const char*, kContacts> kKeypad = {"Keypad 8", "Keypad 2", "Keypad 4", "Keypad 6", "Keypad 0"};
  constexpr std::array<const char*, kContacts> kPad = {"Up", "Down", "Left", "Right", "A"};
  auto bindings = MatrixKeyboard::bindings(rows(false));
  for (std::size_t contact = 0; contact < kContacts; ++contact) {
    bindings[stick_control(0, contact)] = std::string(kKeypad[contact]) + ", Pad1 " + kPad[contact];
    bindings[stick_control(1, contact)] = std::string("Pad2 ") + kPad[contact];
  }
  return bindings;
}

} // namespace vitrine::cores::phc25
