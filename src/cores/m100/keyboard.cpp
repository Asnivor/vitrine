// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/m100/keyboard.h"

namespace vitrine::cores::m100 {
namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

constexpr std::size_t kLines = 9;
constexpr std::size_t kLockLine = 8;
constexpr std::uint8_t kNumContact = 0x10;
constexpr std::uint8_t kCapsContact = 0x20;

// The physical rows. `line` is the strobe (port A of the 8155, and bit 0 of port B for the ninth) and `bit` the column.
std::vector<MatrixRow> rows() {
  return {
      {{{"Key F1", "F1", "", "", 7, 0, "F1", 1.0f, kModifier},
        {"Key F2", "F2", "", "", 7, 1, "F2", 1.0f, kModifier},
        {"Key F3", "F3", "", "", 7, 2, "F3", 1.0f, kModifier},
        {"Key F4", "F4", "", "", 7, 3, "F4", 1.0f, kModifier},
        {"Key F5", "F5", "", "", 7, 4, "F5", 1.0f, kModifier},
        {"Key F6", "F6", "", "", 7, 5, "F6", 1.0f, kModifier},
        {"Key F7", "F7", "", "", 7, 6, "F7", 1.0f, kModifier},
        {"Key F8", "F8", "", "", 7, 7, "F8", 1.0f, kModifier},
        {"Key Paste", "PASTE", "", "", 6, 4, "Insert", 1.0f, kModifier},
        {"Key Label", "LABEL", "", "", 6, 5, "Home", 1.0f, kModifier},
        {"Key Print", "PRINT", "", "", 6, 6, "Page Up", 1.0f, kModifier},
        {"Key Pause", "PAUSE", "BREAK", "", 8, 7, "Page Down", 1.0f, kModifier},
        {"Key Left", "←", "", "", 5, 4, "Left", 0.75f},
        {"Key Right", "→", "", "", 5, 5, "Right", 0.75f},
        {"Key Up", "↑", "", "", 5, 6, "Up", 0.75f},
        {"Key Down", "↓", "", "", 5, 7, "Down", 0.75f}}},
      {{{"Key Esc", "ESC", "", "", 6, 3, "Escape", 1.0f, kModifier},
        {"Key 1", "1", "!", "", 4, 0, "1"},
        {"Key 2", "2", "@", "", 4, 1, "2"},
        {"Key 3", "3", "#", "", 4, 2, "3"},
        {"Key 4", "4", "$", "", 4, 3, "4"},
        {"Key 5", "5", "%", "", 4, 4, "5"},
        {"Key 6", "6", "^", "", 4, 5, "6"},
        {"Key 7", "7", "&", "", 4, 6, "7"},
        {"Key 8", "8", "*", "", 4, 7, "8"},
        {"Key 9", "9", "(", "", 5, 0, "9"},
        {"Key 0", "0", ")", "", 5, 1, "0"},
        {"Key -", "-", "_", "", 5, 2, "-"},
        {"Key =", "=", "+", "", 5, 3, "="},
        {"Key Del", "BKSP", "DEL", "", 6, 1, "Backspace", 1.5f, kModifier}},
       0.25f},
      {{{"Key Tab", "TAB", "", "", 6, 2, "Tab", 1.5f, kModifier},
        {"Key Q", "Q", "", "", 2, 0, "Q"},
        {"Key W", "W", "", "", 2, 1, "W"},
        {"Key E", "E", "", "", 2, 2, "E"},
        {"Key R", "R", "", "", 2, 3, "R"},
        {"Key T", "T", "", "", 2, 4, "T"},
        {"Key Y", "Y", "", "", 2, 5, "Y"},
        {"Key U", "U", "", "4", 2, 6, "U"},
        {"Key I", "I", "", "5", 2, 7, "I"},
        {"Key O", "O", "", "6", 3, 0, "O"},
        {"Key P", "P", "", "", 3, 1, "P"},
        {"Key [", "[", "]", "", 3, 2, "["}},
       0.25f},
      {{{"Key Ctrl", "CTRL", "", "", 8, 1, "Left Ctrl", 1.75f, kShift},
        {"Key A", "A", "", "", 1, 0, "A"},
        {"Key S", "S", "", "", 1, 1, "S"},
        {"Key D", "D", "", "", 1, 2, "D"},
        {"Key F", "F", "", "", 1, 3, "F"},
        {"Key G", "G", "", "", 1, 4, "G"},
        {"Key H", "H", "", "", 1, 5, "H"},
        {"Key J", "J", "", "1", 1, 6, "J"},
        {"Key K", "K", "", "2", 1, 7, "K"},
        {"Key L", "L", "", "3", 0, 7, "L"},
        {"Key ;", ";", ":", "", 3, 3, ";"},
        {"Key '", "'", "\"", "", 3, 4, "'"},
        {"Key Enter", "ENTER", "", "", 6, 7, "Return", 1.75f, kModifier}},
       0.25f},
      {{{"Key Caps Lock", "CAPS LOCK", "", "", -1, 0, "CapsLock", 1.0f, kModifier},
        {"Key Shift", "SHIFT", "", "", 8, 0, "Left Shift, Right Shift", 1.25f, kShift},
        {"Key Z", "Z", "", "", 0, 0, "Z"},
        {"Key X", "X", "", "", 0, 1, "X"},
        {"Key C", "C", "", "", 0, 2, "C"},
        {"Key V", "V", "", "", 0, 3, "V"},
        {"Key B", "B", "", "", 0, 4, "B"},
        {"Key N", "N", "", "", 0, 5, "N"},
        {"Key M", "M", "", "0", 0, 6, "M"},
        {"Key ,", ",", "<", "", 3, 5, ","},
        {"Key .", ".", ">", "", 3, 6, "."},
        {"Key /", "/", "?", "", 3, 7, "/"},
        {"Key Shift", "SHIFT", "", "", 8, 0, "Left Shift, Right Shift", 1.25f, kShift}}},
      {{{"Key Grph", "GRPH", "", "", 8, 2, "Left Alt", 1.0f, kShift},
        {"Key Space", "", "", "", 6, 0, "Space", 7.0f},
        {"Key Code", "CODE", "", "", 8, 3, "Right Alt", 1.0f, kShift},
        {"Key Num", "NUM", "", "", -1, 0, "Right Ctrl", 1.0f, kModifier}},
       2.25f},
  };
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller) : keys_(controller, rows()) {
  caps_.key = keys_.key_index("Key Caps Lock");
  caps_.contact = kCapsContact;
  num_.key = keys_.key_index("Key Num");
  num_.contact = kNumContact;
}

void Keyboard::sample(const emu::InputFrame& input) {
  keys_.sample(input);
  for (Lock* lock : {&caps_, &num_}) {
    const bool held = keys_.pressed(lock->key);
    if (held && !lock->held) {
      lock->down = !lock->down;
    }
    lock->held = held;
  }
}

void Keyboard::release_locks() {
  caps_.down = false;
  num_.down = false;
}

std::uint8_t Keyboard::read(unsigned lines) const {
  std::uint32_t down = 0;
  for (std::size_t line = 0; line < kLines; ++line) {
    if (((lines >> line) & 1) == 0) {
      down |= keys_.line(line);
      if (line == kLockLine) {
        down |= static_cast<std::uint32_t>((caps_.down ? caps_.contact : 0) | (num_.down ? num_.contact : 0));
      }
    }
  }
  return static_cast<std::uint8_t>(~down & 0xFF);
}

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(rows()); }

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    archive.sync("caps_held", caps_.held);
    archive.sync("caps_down", caps_.down);
    archive.sync("num_held", num_.held);
    archive.sync("num_down", num_.down);
  });
}

} // namespace vitrine::cores::m100
