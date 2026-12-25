// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/hector/keyboard.h"

#include <algorithm>
#include <cstring>

namespace vitrine::cores::hector {
namespace {

using emu::KeyboardRow;
using emu::KeyCap;

// MAME hec2hrp.cpp's input ports (KEY.0 to KEY.7), as the keys' legends and matrix positions. The
// shifted characters are the second PORT_CHAR of each key; the Interact's three differences are
// MAME's `interact` port overrides.
constexpr Keyboard::KeyDef kKeys[] = {
    // KEY.0 (port 0x3800): the symbols and controls.
    {0, 0, "Key *", "*", "", "", false, false},
    {0, 1, "Key Space", "SPACE", "", "", true, false},
    {0, 2, "Key Return", "RETURN", "", "", true, false},
    {0, 3, "Key Tab", "TAB", "", "", true, false},
    {0, 4, "Key Backspace", "<--", "", "", true, false},
    {0, 5, "Key Caps Lock", "CAPS LOCK", "", "", true, false},
    {0, 6, "Key Ctrl", "CTRL", "", "", true, true},
    {0, 7, "Key Shift", "SHIFT", "", "", true, true},
    // KEY.1 (port 0x3801): the number row's left end and the punctuation keys.
    {1, 0, "Key 2", "2", "\"", "\"", false, false},
    {1, 1, "Key 1", "1", ">", ">", false, false},
    {1, 2, "Key 0", "0", "<", "<", false, false},
    {1, 3, "Key /", "/", "@", "", false, false},
    {1, 4, "Key .", ".", "&", "", false, false},
    {1, 5, "Key -", "-", "_", "_", false, false},
    {1, 6, "Key ,", ",", "#", "", false, false},
    {1, 7, "Key +", "+", "^", "^", false, false},
    // KEY.2 (port 0x3802): the rest of the number row.
    {2, 1, "Key 9", "9", ")", ")", false, false},
    {2, 2, "Key 8", "8", "(", "(", false, false},
    {2, 3, "Key 7", "7", ":", ":", false, false},
    {2, 4, "Key 6", "6", "!", "!", false, false},
    {2, 5, "Key 5", "5", "%", "%", false, false},
    {2, 6, "Key 4", "4", "$", "$", false, false},
    {2, 7, "Key 3", "3", "'", "'", false, false},
    // KEY.3 (port 0x3803): B, A and three punctuation keys.
    {3, 0, "Key B", "B", "", "", false, false},
    {3, 1, "Key A", "A", "", "", false, false},
    {3, 3, "Key ?", "?", "", "", false, false},
    {3, 5, "Key =", "=", "", "", false, false},
    {3, 7, "Key ;", ";", "", "", false, false},
    // KEY.4 (port 0x3804).
    {4, 0, "Key J", "J", "", "", false, false},
    {4, 1, "Key I", "I", "", "", false, false},
    {4, 2, "Key H", "H", "", "", false, false},
    {4, 3, "Key G", "G", "", "", false, false},
    {4, 4, "Key F", "F", "", "", false, false},
    {4, 5, "Key E", "E", "", "", false, false},
    {4, 6, "Key D", "D", "", "", false, false},
    {4, 7, "Key C", "C", "", "", false, false},
    // KEY.5 (port 0x3805).
    {5, 0, "Key R", "R", "", "", false, false},
    {5, 1, "Key Q", "Q", "", "", false, false},
    {5, 2, "Key P", "P", "", "", false, false},
    {5, 3, "Key O", "O", "", "", false, false},
    {5, 4, "Key N", "N", "", "", false, false},
    {5, 5, "Key M", "M", "", "", false, false},
    {5, 6, "Key L", "L", "", "", false, false},
    {5, 7, "Key K", "K", "", "", false, false},
    // KEY.6 (port 0x3806).
    {6, 0, "Key Z", "Z", "", "", false, false},
    {6, 1, "Key Y", "Y", "", "", false, false},
    {6, 2, "Key X", "X", "", "", false, false},
    {6, 3, "Key W", "W", "", "", false, false},
    {6, 4, "Key V", "V", "", "", false, false},
    {6, 5, "Key U", "U", "", "", false, false},
    {6, 6, "Key T", "T", "", "", false, false},
    {6, 7, "Key S", "S", "", "", false, false},
};

// KEY.7 (port 0x3807): joystick directions, active low. MAME's map: joystick 0's four directions
// then joystick 1's.
constexpr const char* kStickControls[2][4] = {
    {"P1 Left", "P1 Right", "P1 Up", "P1 Down"},
    {"P2 Left", "P2 Right", "P2 Up", "P2 Down"},
};

// The real rows of the machine, left to right. The legends come from kKeys; widths are in standard keys.
constexpr const char* kRows[5][15] = {
    {"Key 1", "Key 2", "Key 3", "Key 4", "Key 5", "Key 6", "Key 7", "Key 8", "Key 9", "Key 0", "Key -", "Key +",
     "Key Backspace", nullptr, nullptr},
    {"Key Tab", "Key A", "Key Z", "Key E", "Key R", "Key T", "Key Y", "Key U", "Key I", "Key O", "Key P", "Key ?",
     "Key =", "Key *", nullptr},
    {"Key Caps Lock", "Key Q", "Key S", "Key D", "Key F", "Key G", "Key H", "Key J", "Key K", "Key L", "Key M",
     "Key Return", nullptr, nullptr, nullptr},
    {"Key Shift", "Key W", "Key X", "Key C", "Key V", "Key B", "Key N", "Key ,", "Key .", "Key /", "Key ;", "Key Shift",
     nullptr, nullptr, nullptr},
    {"Key Ctrl", "Key Space", nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
     nullptr, nullptr, nullptr},
};
constexpr int kRowCounts[5] = {13, 14, 12, 12, 2};

// The Interact's own rows, from a photograph of one (ui/models/README.md): QWERTY, with the lock and Tab beside the
// space bar.
constexpr const char* kInteractRows[5][15] = {
    {"Key 1", "Key 2", "Key 3", "Key 4", "Key 5", "Key 6", "Key 7", "Key 8", "Key 9", "Key 0", "Key -", "Key +",
     nullptr, nullptr, nullptr},
    {"Key Q", "Key W", "Key E", "Key R", "Key T", "Key Y", "Key U", "Key I", "Key O", "Key P", "Key =", "Key Return",
     nullptr, nullptr, nullptr},
    {"Key A", "Key S", "Key D", "Key F", "Key G", "Key H", "Key J", "Key K", "Key L", "Key ;", "Key *", "Key /",
     nullptr, nullptr, nullptr},
    {"Key Shift", "Key Z", "Key X", "Key C", "Key V", "Key B", "Key N", "Key M", "Key ,", "Key .", "Key ?", "Key Shift",
     nullptr, nullptr, nullptr},
    {"Key Caps Lock", "Key Tab", "Key Space", "Key Backspace", "Key Ctrl", nullptr, nullptr, nullptr, nullptr, nullptr,
     nullptr, nullptr, nullptr, nullptr, nullptr},
};
constexpr int kInteractRowCounts[5] = {12, 12, 12, 12, 5};

float key_width(const char* control) {
  if (std::strcmp(control, "Key Space") == 0) {
    return 8.0f;
  }
  if (std::strcmp(control, "Key Return") == 0 || std::strcmp(control, "Key Tab") == 0 ||
      std::strcmp(control, "Key Backspace") == 0 || std::strcmp(control, "Key Caps Lock") == 0 ||
      std::strcmp(control, "Key Shift") == 0 || std::strcmp(control, "Key Ctrl") == 0) {
    return 1.5f;
  }
  return 1.0f;
}

} // namespace

const Keyboard::KeyDef* Keyboard::find(const char* control) const {
  for (const auto& def : kKeys) {
    if (std::strcmp(def.control, control) == 0) {
      return &def;
    }
  }
  return nullptr;
}

Keyboard::Keyboard(emu::ControllerDefinition& controller, bool interact) {
  for (auto& row : buttons_) {
    row.fill(-1);
  }
  interact_ = interact;
  for (const auto& def : kKeys) {
    const int button = static_cast<int>(controller.add_button(def.control, "Keyboard"));
    buttons_[static_cast<std::size_t>(def.line)][static_cast<std::size_t>(def.bit)] = button;
  }
  // Joystick directions share the matrix's last line (port 7).
  for (int player = 0; player < 2; ++player) {
    for (int direction = 0; direction < 4; ++direction) {
      const auto index = static_cast<std::size_t>(player * 4 + direction);
      const std::string name = kStickControls[player][direction];
      const auto category = player == 0 ? "Joystick 1" : "Joystick 2";
      buttons_[7][index] = static_cast<int>(controller.add_button(name, category));
    }
  }
  for (int player = 0; player < 2; ++player) {
    const std::string prefix = "P" + std::to_string(player + 1) + " ";
    const auto category = player == 0 ? "Joystick 1" : "Joystick 2";
    fire_[static_cast<std::size_t>(player)] = static_cast<int>(controller.add_button(prefix + "Fire", category));
    pot_plus_[static_cast<std::size_t>(player)] = static_cast<int>(controller.add_button(prefix + "Pot +", category));
    pot_minus_[static_cast<std::size_t>(player)] = static_cast<int>(controller.add_button(prefix + "Pot -", category));
  }
  for (auto& p : ports_) {
    p = 0xFF;
  }
}

void Keyboard::sample(const emu::InputFrame& input) {
  for (int line = 0; line < 8; ++line) {
    std::uint8_t value = 0xFF;
    for (int bit = 0; bit < 8; ++bit) {
      const int button = buttons_[static_cast<std::size_t>(line)][static_cast<std::size_t>(bit)];
      if (button >= 0 && input.pressed(static_cast<std::size_t>(button))) {
        value = static_cast<std::uint8_t>(value & ~(1u << bit));
      }
    }
    ports_[static_cast<std::size_t>(line)] = value;
  }
  for (int player = 0; player < 2; ++player) {
    const auto p = static_cast<std::size_t>(player);
    fire_state_[p] = input.pressed(static_cast<std::size_t>(fire_[p]));
    pot_plus_state_[p] = input.pressed(static_cast<std::size_t>(pot_plus_[p]));
    pot_minus_state_[p] = input.pressed(static_cast<std::size_t>(pot_minus_[p]));
  }
}

std::vector<KeyboardRow> Keyboard::layout() const {
  std::vector<KeyboardRow> rows;
  rows.reserve(5);
  for (int r = 0; r < 5; ++r) {
    auto& row = rows.emplace_back();
    for (int k = 0; k < (interact_ ? kInteractRowCounts[r] : kRowCounts[r]); ++k) {
      const char* control = interact_ ? kInteractRows[r][k] : kRows[r][k];
      const KeyDef* def = find(control);
      KeyCap cap;
      cap.control = control;
      if (def != nullptr) {
        cap.label = def->label;
        // "Key Shift" appears twice; the keyboard's legends are the same either side.
        cap.alt = interact_ ? def->alt_interact : def->alt_french;
        cap.modifier = def->modifier;
        cap.sticky = def->sticky;
      } else {
        cap.label = control;
      }
      cap.width = key_width(control);
      row.keys.push_back(std::move(cap));
    }
  }
  return rows;
}

std::map<std::string, std::string> Keyboard::bindings() {
  // MAME's PORT_CODE names, as SDL's scancode names: the AZERTY letters and symbols are typed on the
  // host keys where they sit on a French keyboard. The legends are the machine's own.
  std::map<std::string, std::string> out{
      {"Key *", "\\"},
      {"Key Space", "Space"},
      {"Key Return", "Return"},
      {"Key Tab", "Tab"},
      {"Key Backspace", "Backspace"},
      {"Key Caps Lock", "CapsLock"},
      {"Key Ctrl", "Left Ctrl"},
      {"Key Shift", "Left Shift, Right Shift"},
      {"Key /", "."},
      {"Key .", ","},
      {"Key -", "-"},
      {"Key ,", "M"},
      {"Key +", "="},
      {"Key ?", "["},
      {"Key =", "]"},
      {"Key ;", "/"},
      {"P1 Up", "Up, Pad1 Up"},
      {"P1 Down", "Down, Pad1 Down"},
      {"P1 Left", "Left, Pad1 Left"},
      {"P1 Right", "Right, Pad1 Right"},
      {"P1 Fire", "` , Pad1 A"},
      {"P1 Pot +", "Insert"},
      {"P1 Pot -", "Delete"},
      {"P2 Up", "Keypad 5, Pad2 Up"},
      {"P2 Down", "Keypad 2, Pad2 Down"},
      {"P2 Left", "Keypad 1, Pad2 Left"},
      {"P2 Right", "Keypad 3, Pad2 Right"},
      {"P2 Fire", "Keypad Plus, Pad2 A"},
      {"P2 Pot +", "Home"},
      {"P2 Pot -", "End"},
  };
  // MAME's key codes for the AZERTY letter positions (KEYCODE_Q is the key labelled A, etc.).
  static constexpr const char* kLetterHost[26] = {"Q", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", ";",
                                                  "N", "O", "P", "A", "R", "S", "T", "U", "V", "Z", "X", "Y", "W"};
  for (int i = 0; i < 26; ++i) {
    out[std::string("Key ") + static_cast<char>('A' + i)] = kLetterHost[i];
  }
  for (char digit = '0'; digit <= '9'; ++digit) {
    out[std::string("Key ") + digit] = std::string(1, digit);
  }
  return out;
}

} // namespace vitrine::cores::hector
