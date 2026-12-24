// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The contacts are documented by MAME's RX-78 driver (src/mame/bandai/rx78.cpp, BSD-3-Clause, Angelo Salese, Robbbert);
// the rows and legends are the machine's, from photographs.

#include "cores/rx78/keyboard.h"

#include <cstddef>

namespace vitrine::cores::rx78 {
namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;
constexpr auto kShift = MatrixKey::kShift;

constexpr std::array<const char*, 6> kStickContacts = {"Up", "Down", "Left", "Right", "Button 1", "Button 2"};

std::string stick_control(std::size_t stick, std::size_t contact) {
  return "P" + std::to_string(stick + 1) + " " + kStickContacts[contact];
}

MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

std::vector<MatrixRow> rows() {
  return {{{{"Key Left", "←", "", "", 7, 4, "Left", 1.0f, kAccent},
            {"Key Right", "→", "", "", 7, 3, "Right", 1.0f, kAccent},
            {"Key Up", "↑", "", "", 7, 2, "Up", 1.0f, kAccent},
            {"Key Down", "↓", "", "", 7, 1, "Down", 1.0f, kAccent},
            gap(1.0f),
            {"Key Clr Home", "CLR HOME", "", "", 7, 5, "Home", 1.0f, kModifier},
            {"Key Inst Del", "INST DEL", "", "", 7, 7, "Backspace", 1.0f, kModifier}},
           7.5f},
          {{{"Key 1", "1", "!", "", 1, 1, "1"},
            {"Key 2", "2", "\"", "", 1, 2, "2"},
            {"Key 3", "3", "#", "", 1, 3, "3"},
            {"Key 4", "4", "$", "", 1, 4, "4"},
            {"Key 5", "5", "%", "", 1, 5, "5"},
            {"Key 6", "6", "&", "", 1, 6, "6"},
            {"Key 7", "7", "'", "", 1, 7, "7"},
            {"Key 8", "8", "(", "", 2, 0, "8"},
            {"Key 9", "9", ")", "", 2, 1, "9"},
            {"Key 0", "0", "", "", 1, 0, "0"},
            {"Key -", "-", "=", "", 2, 5, "-"},
            {"Key Vertical Arrow", "↑", "↓", "", 6, 6, "="},
            {"Key \\", "\\", "|", "", 6, 4, "`"},
            {"Key Stop", "STOP", "", "", 8, 3, "End", 1.0f, kModifier}},
           0.5f},
          {{{"Key Ctrl", "CTRL", "", "", 9, 0, "Left Ctrl, Right Ctrl", 1.0f, kShift},
            {"Key Q", "Q", "", "", 5, 1, "Q"},
            {"Key W", "W", "", "", 5, 7, "W"},
            {"Key E", "E", "", "", 3, 5, "E"},
            {"Key R", "R", "", "", 5, 2, "R"},
            {"Key T", "T", "", "", 5, 4, "T"},
            {"Key Y", "Y", "", "", 6, 1, "Y"},
            {"Key U", "U", "", "", 5, 5, "U"},
            {"Key I", "I", "", "", 4, 1, "I"},
            {"Key O", "O", "", "", 4, 7, "O"},
            {"Key P", "P", "", "", 5, 0, "P"},
            {"Key @", "@", "`", "", 3, 0, "["},
            {"Key [", "[", "{", "", 6, 3, "]"},
            {"Key Return", "RETURN", "", "", 8, 5, "Return", 1.5f, kModifier}}},
          {{{"Key Shift Lock", "SFT LOCK", "", "", 8, 7, "CapsLock", 1.25f, kModifier},
            {"Key A", "A", "", "", 3, 1, "A"},
            {"Key S", "S", "", "", 5, 3, "S"},
            {"Key D", "D", "", "", 3, 4, "D"},
            {"Key F", "F", "", "", 3, 6, "F"},
            {"Key G", "G", "", "", 3, 7, "G"},
            {"Key H", "H", "", "", 4, 0, "H"},
            {"Key J", "J", "", "", 4, 2, "J"},
            {"Key K", "K", "", "", 4, 3, "K"},
            {"Key L", "L", "", "", 4, 4, "L"},
            {"Key ;", ";", "+", "", 2, 3, ";"},
            {"Key :", ":", "*", "", 2, 2, "'"},
            {"Key ]", "]", "}", "", 6, 5, "\\"}}},
          {{{"Key Shift", "SHIFT", "", "", 9, 2, "Left Shift, Right Shift", 1.75f, kShift},
            {"Key Z", "Z", "", "", 6, 2, "Z"},
            {"Key X", "X", "", "", 6, 0, "X"},
            {"Key C", "C", "", "", 3, 3, "C"},
            {"Key V", "V", "", "", 5, 6, "V"},
            {"Key B", "B", "", "", 3, 2, "B"},
            {"Key N", "N", "", "", 4, 6, "N"},
            {"Key M", "M", "", "", 4, 5, "M"},
            {"Key ,", ",", "<", "", 2, 4, ","},
            {"Key .", ".", ">", "", 2, 6, "."},
            {"Key /", "/", "?", "", 2, 7, "/"},
            {"Key Horizontal Arrow", "←", "→", "", 6, 7, "Insert"},
            {"Key Shift", "SHIFT", "", "", 9, 2, "", 1.5f, kShift}}},
          {{{"Key Space", "", "", "", 7, 0, "Space", 5.0f}}, 5.0f}};
}

// A stick has a contact for each of its eight directions, one of them closed at a time: the row, from the stick's
// first, and the bit.
struct Contact {
  std::size_t row;
  int bit;
};
constexpr Contact kUpContact{0, 0};
constexpr Contact kUpLeft{0, 1};
constexpr Contact kLeftContact{0, 2};
constexpr Contact kFirstButton{0, 3};
constexpr Contact kDownLeft{1, 0};
constexpr Contact kUpRight{1, 1};
constexpr Contact kDownContact{2, 0};
constexpr Contact kDownRight{2, 1};
constexpr Contact kRightContact{2, 2};
constexpr Contact kSecondButton{2, 3};

} // namespace

Controls::Controls(emu::ControllerDefinition& controller) : keyboard_(controller, rows()) {
  for (std::size_t index = 0; index < buttons_.size(); ++index) {
    buttons_[index] = controller.add_button(stick_control(index / kContacts, index % kContacts), "Joystick");
  }
}

void Controls::sample(const emu::InputFrame& input) {
  constexpr std::size_t kFirstStickRow = 10;
  constexpr std::size_t kStickRows = 3;
  keyboard_.sample(input);
  rows_.fill(0);
  for (std::size_t row = 1; row < kFirstStickRow; ++row) {
    rows_[row] = static_cast<std::uint8_t>(keyboard_.line(row));
  }
  for (std::size_t stick = 0; stick < kSticks; ++stick) {
    const auto down = [&](std::size_t contact) { return input.pressed(buttons_[stick * kContacts + contact]); };
    // The first stick's contacts are on the low four data lines and the second's on the high four, by MAME; both
    // appear on both here, as in Takeda Toshiya's eRX-78, whichever a program looks at.
    const auto close = [&](Contact contact) {
      rows_[kFirstStickRow + stick * kStickRows + contact.row] |= static_cast<std::uint8_t>(0x11 << contact.bit);
    };
    const bool up = down(0) && !down(1);
    const bool lower = down(1) && !down(0);
    const bool left = down(2) && !down(3);
    const bool right = down(3) && !down(2);
    if (up) {
      close(left ? kUpLeft : right ? kUpRight : kUpContact);
    } else if (lower) {
      close(left ? kDownLeft : right ? kDownRight : kDownContact);
    } else if (left) {
      close(kLeftContact);
    } else if (right) {
      close(kRightContact);
    }
    if (down(4)) {
      close(kFirstButton);
    }
    if (down(5)) {
      close(kSecondButton);
    }
  }
  for (std::size_t row = 1; row < rows_.size(); ++row) {
    rows_[0] |= rows_[row];
  }
}

std::map<std::string, std::string> Controls::bindings() {
  constexpr std::array<const char*, kContacts> kKeypad = {"Keypad 8", "Keypad 2", "Keypad 4",
                                                          "Keypad 6", "Keypad 0", "Keypad ."};
  constexpr std::array<const char*, kContacts> kPad = {"Up", "Down", "Left", "Right", "A", "B"};
  auto bindings = MatrixKeyboard::bindings(rows());
  for (std::size_t contact = 0; contact < kContacts; ++contact) {
    bindings[stick_control(0, contact)] = std::string(kKeypad[contact]) + ", Pad1 " + kPad[contact];
    bindings[stick_control(1, contact)] = std::string("Pad2 ") + kPad[contact];
  }
  return bindings;
}

} // namespace vitrine::cores::rx78
