// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/kc87/keyboard.h"

namespace vitrine::cores::kc87 {
namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

// A joystick's five contacts are on columns 0 to 4; its common wire is row 6 (the first) or 7 (the second), so they
// are the cursor keys and ESC, or the shifts and LIST, over again.
constexpr const char* kContactNames[] = {"Left", "Right", "Down", "Up", "Fire"};
constexpr std::size_t kFirstStickRow = 6;

// The physical rows are those of the KC 85/1's and KC 87's keyboard (the Z 9001's keys are smaller, in the same
// places). `line` is the row on port B, `bit` the column on port A as the operating system decodes them. Letters are
// capitals, and small with SHIFT. The red RESET at the end of the top row is the machine's reset button.
std::vector<MatrixRow> rows() {
  return {
      {{{"Key Contr", "CONTR", "", "", 7, 2, "Left Ctrl, Right Ctrl", 1.0f, kShift},
        {"Key 1", "1", "!", "", 0, 1, "1"},
        {"Key 2", "2", "\"", "", 0, 2, "2"},
        {"Key 3", "3", "#", "", 0, 3, "3"},
        {"Key 4", "4", "$", "", 0, 4, "4"},
        {"Key 5", "5", "%", "", 0, 5, "5"},
        {"Key 6", "6", "&", "", 0, 6, "6"},
        {"Key 7", "7", "'", "", 0, 7, "7"},
        {"Key 8", "8", "(", "", 1, 0, "8"},
        {"Key 9", "9", ")", "", 1, 1, "9"},
        {"Key 0", "0", "_", "", 0, 0, "0"},
        {"Key @", "@", "", "", 2, 0, "`"},
        {"Key Pause", "PAUSE", "CONT", "", 5, 4, "F6", 1.0f, kModifier}}},
      {{{"Key Color", "COLOR", "", "", 7, 1, "Tab", 1.0f, kModifier},
        {"Key Q", "Q", "", "", 4, 1, "Q"},
        {"Key W", "W", "", "", 4, 7, "W"},
        {"Key E", "E", "", "", 2, 5, "E"},
        {"Key R", "R", "", "", 4, 2, "R"},
        {"Key T", "T", "", "", 4, 4, "T"},
        {"Key Z", "Z", "", "", 5, 2, "Z"},
        {"Key U", "U", "", "", 4, 5, "U"},
        {"Key I", "I", "", "", 3, 1, "I"},
        {"Key O", "O", "", "", 3, 7, "O"},
        {"Key P", "P", "", "", 4, 0, "P"},
        {"Key ^", "^", "", "", 5, 6, "["},
        {"Key Ins", "INS", "DEL", "", 5, 5, "Insert", 1.0f, kModifier},
        {"Key List", "LIST", "", "", 7, 4, "F7", 1.0f, kModifier}}},
      {{{"Key Graphic", "GRAPHIC", "", "", 7, 3, "F5", 1.0f, kModifier},
        {"Key A", "A", "", "", 2, 1, "A"},
        {"Key S", "S", "", "", 4, 3, "S"},
        {"Key D", "D", "", "", 2, 4, "D"},
        {"Key F", "F", "", "", 2, 6, "F"},
        {"Key G", "G", "", "", 2, 7, "G"},
        {"Key H", "H", "", "", 3, 0, "H"},
        {"Key J", "J", "", "", 3, 2, "J"},
        {"Key K", "K", "", "", 3, 3, "K"},
        {"Key L", "L", "", "", 3, 4, "L"},
        {"Key :", ":", "*", "", 1, 2, "'"},
        {"Key ?", "?", "/", "", 1, 7, "/"},
        {"Key Esc", "ESC", "CL LN", "", 6, 4, "Escape", 1.0f, kModifier},
        {"Key Run", "RUN", "", "", 7, 5, "F8", 1.5f, kModifier}},
       0.25f},
      {{{"Key Y", "Y", "", "", 5, 1, "Y"},
        {"Key X", "X", "", "", 5, 0, "X"},
        {"Key C", "C", "", "", 2, 3, "C"},
        {"Key V", "V", "", "", 4, 6, "V"},
        {"Key B", "B", "", "", 2, 2, "B"},
        {"Key N", "N", "", "", 3, 6, "N"},
        {"Key M", "M", "", "", 3, 5, "M"},
        {"Key ,", ",", "<", "", 1, 4, ","},
        {"Key .", ".", ">", "", 1, 6, "."},
        {"Key ;", ";", "+", "", 1, 3, ";"},
        {"Key =", "=", "-", "", 1, 5, "=, -"},
        {"Key Tab", "|←", "→|", "", 5, 3, "Home", 1.0f, kModifier},
        {"Key Stop", "STOP", "", "", 6, 6, "End", 1.5f, kModifier}},
       1.5f},
      {{{"Key Shift", "SHIFT", "", "", 7, 0, "Left Shift, Right Shift", 1.5f, kShift},
        {"Key Left", "←", "", "", 6, 0, "Left, Backspace"},
        {"Key Right", "→", "", "", 6, 1, "Right"},
        {"Key Space", "", "", "", 6, 7, "Space", 4.0f},
        {"Key Up", "↑", "", "", 6, 3, "Up"},
        {"Key Down", "↓", "", "", 6, 2, "Down"},
        {"Key Shift", "SHIFT", "", "", 7, 0, "Left Shift, Right Shift", 1.5f, kShift},
        {"Key Shift Lock", "SHIFT LOCK", "", "", 7, 6, "CapsLock", 1.0f, kModifier},
        {"Key Enter", "ENTER", "", "", 6, 5, "Return", 1.5f, kModifier}},
       0.25f},
  };
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller) : keys_(controller, kc87::rows()) {
  for (std::size_t stick = 0; stick < kSticks; ++stick) {
    for (std::size_t contact = 0; contact < kContacts; ++contact) {
      stick_buttons_[stick][contact] =
          controller.add_button("P" + std::to_string(stick + 1) + " " + kContactNames[contact], "Joystick");
    }
  }
}

void Keyboard::sample(const emu::InputFrame& input) {
  keys_.sample(input);
  for (std::size_t row = 0; row < kLines; ++row) {
    closed_[row] = static_cast<std::uint8_t>(keys_.line(row));
  }
  for (std::size_t stick = 0; stick < kSticks; ++stick) {
    for (std::size_t contact = 0; contact < kContacts; ++contact) {
      if (input.pressed(stick_buttons_[stick][contact])) {
        auto& row = closed_[kFirstStickRow + stick];
        row = static_cast<std::uint8_t>(row | (1u << contact));
      }
    }
  }
}

std::uint8_t Keyboard::columns(std::uint8_t driven_columns, std::uint8_t driven_rows) const {
  std::uint8_t level = driven_columns;
  for (std::size_t row = 0; row < kLines; ++row) {
    if (((driven_rows >> row) & 1) == 0) {
      level = static_cast<std::uint8_t>(level & ~closed_[row]);
    }
  }
  return level;
}

std::uint8_t Keyboard::rows(std::uint8_t driven_columns, std::uint8_t driven_rows) const {
  std::uint8_t level = driven_rows;
  for (std::size_t row = 0; row < kLines; ++row) {
    if ((closed_[row] & ~driven_columns) != 0) {
      level = static_cast<std::uint8_t>(level & ~(1u << row));
    }
  }
  return level;
}

std::map<std::string, std::string> Keyboard::bindings() {
  auto out = MatrixKeyboard::bindings(kc87::rows());
  out.insert({{"P1 Left", "Keypad 4"},
              {"P1 Right", "Keypad 6"},
              {"P1 Down", "Keypad 2"},
              {"P1 Up", "Keypad 8"},
              {"P1 Fire", "Keypad 0"}});
  return out;
}

} // namespace vitrine::cores::kc87
