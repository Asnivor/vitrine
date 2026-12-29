// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// copyright-holders:Raphael Nabet
// Derived from: MAME @ db241df3f0 src/mame/tomy/tutor.cpp (the contacts of the keys and the controllers)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/tutor/keyboard.h"

namespace vitrine::cores::tutor {
namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;
constexpr auto kShift = MatrixKey::kShift;

// The rows of the Tutor's case, from the arrows down.
std::vector<MatrixRow> tutor_rows() {
  return {
      {{{"Key Left", "←", "", "", 7, 0, "Left", 1.0f, kAccent},
        {"Key Up", "↑", "", "", 7, 1, "Up", 1.0f, kAccent},
        {"Key Down", "↓", "", "", 7, 2, "Down", 1.0f, kAccent},
        {"Key Right", "→", "", "", 7, 3, "Right", 1.0f, kAccent}},
       8.5f},
      {{{"Key 1", "1", "!", "", 0, 0, "1"},
        {"Key 2", "2", "\"", "", 0, 1, "2"},
        {"Key 3", "3", "#", "", 1, 0, "3"},
        {"Key 4", "4", "$", "", 1, 1, "4"},
        {"Key 5", "5", "%", "", 2, 0, "5"},
        {"Key 6", "6", "&", "", 2, 1, "6"},
        {"Key 7", "7", "'", "", 3, 0, "7"},
        {"Key 8", "8", "(", "", 3, 1, "8"},
        {"Key 9", "9", ")", "", 3, 2, "9"},
        {"Key 0", "0", "=", "", 4, 0, "0"},
        {"Key -", "-", "♭", "", 4, 1, "-"},
        {"Key °", "°", "^", "", 5, 2, "="},
        {"Key Mon", "MON", "", "", 6, 3, "F1", 1.0f, kModifier}}},
      {{{"Key Q", "Q", "", "", 0, 2, "Q"},
        {"Key W", "W", "", "", 0, 3, "W"},
        {"Key E", "E", "", "", 1, 2, "E"},
        {"Key R", "R", "", "", 1, 3, "R"},
        {"Key T", "T", "", "", 2, 2, "T"},
        {"Key Y", "Y", "", "", 2, 3, "Y"},
        {"Key U", "U", "", "", 3, 3, "U"},
        {"Key I", "I", "", "", 3, 4, "I"},
        {"Key O", "O", "", "", 4, 2, "O"},
        {"Key P", "P", "", "", 4, 3, "P"},
        {"Key _", "_", "@", "", 5, 3, "["},
        {"Key Enter", "RT", "", "", 6, 4, "Return", 1.4f, kModifier}},
       0.5f},
      {{{"Key A", "A", "", "", 0, 4, "A"},
        {"Key S", "S", "", "", 0, 5, "S"},
        {"Key D", "D", "", "", 1, 4, "D"},
        {"Key F", "F", "", "", 1, 5, "F"},
        {"Key G", "G", "", "", 2, 4, "G"},
        {"Key H", "H", "", "", 2, 5, "H"},
        {"Key J", "J", "", "", 3, 5, "J"},
        {"Key K", "K", "", "", 3, 6, "K"},
        {"Key L", "L", "", "", 4, 4, "L"},
        {"Key ;", ";", "+", "", 4, 5, ";"},
        {"Key :", ":", "*", "", 5, 4, "'"},
        {"Key [", "[", "{", "", 5, 5, "]"}},
       0.8f},
      {{{"Key Z", "Z", "", "", 0, 6, "Z"},
        {"Key X", "X", "", "", 0, 7, "X"},
        {"Key C", "C", "", "", 1, 6, "C"},
        {"Key V", "V", "", "", 1, 7, "V"},
        {"Key B", "B", "", "", 2, 6, "B"},
        {"Key N", "N", "", "", 2, 7, "N"},
        {"Key M", "M", "", "", 3, 7, "M"},
        {"Key ,", ",", "<", "", 4, 6, ","},
        {"Key .", ".", ">", "", 4, 7, "."},
        {"Key /", "/", "?", "", 5, 6, "/"},
        {"Key ]", "]", "}", "", 5, 7, "\\"}},
       1.2f},
      {{{"Key Lock", "LOCK", "", "", 6, 1, "CapsLock", 1.0f, kModifier},
        {"Key Shift", "SHIFT", "", "", 6, 2, "Left Shift, Right Shift", 1.0f, kShift},
        {"", "", "", "", -1, 0, "", 1.0f},
        {"Key Space", "", "", "", 6, 7, "Space", 6.0f},
        {"", "", "", "", -1, 0, "", 1.0f},
        {"Key Mod", "MOD", "", "", 6, 6, "F2", 1.0f, kModifier}},
       0.8f},
  };
}

std::vector<MatrixRow> junior_rows() {
  return {
      {{{"Key Mon", "MONITOR", "", "", 1, 5, "F1", 1.6f, kModifier},
        {"Key Mod", "MODE", "", "", 1, 4, "F2", 1.6f, kModifier},
        {"Key Pallet", "PALLET", "", "", 1, 3, "F3", 1.6f, kModifier},
        {"Key Enter", "ENTER", "", "", 1, 2, "Return", 1.6f, kModifier}}},
      {{{"Key 1", "1", "", "", 1, 6, "1", 1.6f},
        {"Key 2", "2", "", "", 1, 7, "2", 1.6f},
        {"Key Colour Left", "L", "", "", 2, 2, ",", 1.6f},
        {"Key Colour Right", "R", "", "", 2, 3, ".", 1.6f}}},
      {{{"Key Left", "←", "", "", 2, 4, "Left", 1.6f, kAccent},
        {"Key Up", "↑", "", "", 2, 5, "Up", 1.6f, kAccent},
        {"Key Down", "↓", "", "", 2, 6, "Down", 1.6f, kAccent},
        {"Key Right", "→", "", "", 2, 7, "Right", 1.6f, kAccent}}},
  };
}

// A controller's contacts, on bits 2 to 7 of rows 4 and 5.
constexpr const char* kContactNames[] = {"SL", "SR", "Down", "Left", "Up", "Right"};
constexpr int kFirstContact = 2;
constexpr std::size_t kFirstController = 4;

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller, bool junior)
    : keys_(controller, junior ? junior_rows() : tutor_rows()), junior_(junior) {
  if (junior) {
    return;
  }
  for (std::size_t player = 0; player < controllers_.size(); ++player) {
    for (std::size_t contact = 0; contact < kContacts; ++contact) {
      const std::string name = "P" + std::to_string(player + 1) + " " + kContactNames[contact];
      controllers_[player][contact] = controller.add_button(name, "Controllers");
    }
  }
}

void Keyboard::sample(const emu::InputFrame& input) {
  keys_.sample(input);
  for (std::size_t index = 0; index < kRows; ++index) {
    down_[index] = static_cast<std::uint8_t>(keys_.line(index) & 0xFF);
  }
  if (junior_) {
    return;
  }
  for (std::size_t player = 0; player < controllers_.size(); ++player) {
    unsigned closed = 0;
    for (std::size_t contact = 0; contact < kContacts; ++contact) {
      closed |= input.pressed(controllers_[player][contact]) ? 1u << (kFirstContact + contact) : 0u;
    }
    down_[kFirstController + player] = static_cast<std::uint8_t>(down_[kFirstController + player] | closed);
  }
}

std::map<std::string, std::string> Keyboard::bindings() {
  auto out = MatrixKeyboard::bindings(tutor_rows());
  out.merge(MatrixKeyboard::bindings(junior_rows()));
  out.insert({{"P1 Left", "Keypad 4"},
              {"P1 Right", "Keypad 6"},
              {"P1 Down", "Keypad 2"},
              {"P1 Up", "Keypad 8"},
              {"P1 SL", "Keypad 0"},
              {"P1 SR", "Keypad ."},
              {"P2 Left", "Pad2 Left"},
              {"P2 Right", "Pad2 Right"},
              {"P2 Down", "Pad2 Down"},
              {"P2 Up", "Pad2 Up"},
              {"P2 SL", "Pad2 A"},
              {"P2 SR", "Pad2 B"}});
  return out;
}

} // namespace vitrine::cores::tutor
