// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The keys' places in the matrix are those of MAME's mindset.cpp (BSD-3-Clause).

#include "cores/mindset/keyboard.h"

#include <span>

namespace vitrine::cores::mindset {
namespace {

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;
constexpr auto kShift = MatrixKey::kShift;

MatrixKey key(int row, int bit, const char* control, const char* label, const char* shifted, const char* host,
              float width = 1.0f, std::uint8_t look = kPlain) {
  return {control, label, shifted, "", row, bit, host, width, look};
}
MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

// F1 to F12 are the host's own keys, so the function keys have left Alt with a digit.
std::vector<MatrixRow> rows() {
  return {
      {{key(2, 0, "Key F1", "F1", "", "Left Alt + 1", 1.0f, kModifier),
        key(2, 1, "Key F2", "F2", "", "Left Alt + 2", 1.0f, kModifier),
        key(2, 2, "Key F3", "F3", "", "Left Alt + 3", 1.0f, kModifier),
        key(2, 3, "Key F4", "F4", "", "Left Alt + 4", 1.0f, kModifier),
        key(2, 4, "Key F5", "F5", "", "Left Alt + 5", 1.0f, kModifier), gap(0.5f),
        key(2, 5, "Key F6", "F6", "", "Left Alt + 6", 1.0f, kModifier),
        key(2, 6, "Key F7", "F7", "", "Left Alt + 7", 1.0f, kModifier),
        key(2, 7, "Key F8", "F8", "", "Left Alt + 8", 1.0f, kModifier),
        key(1, 0, "Key F9", "F9", "", "Left Alt + 9", 1.0f, kModifier),
        key(1, 1, "Key F10", "F10", "", "Left Alt + 0", 1.0f, kModifier), gap(0.5f),
        key(1, 2, "Key Start", "START", "", "Left Alt + S", 1.5f, kAccent),
        key(1, 3, "Key Pause", "PAUSE", "", "Left Alt + P", 1.5f, kAccent),
        key(1, 4, "Key Sys Config", "SYS CONFIG", "", "Left Alt + C", 1.5f, kAccent),
        key(1, 5, "Key Reset", "RESET", "", "Left Alt + R", 1.5f, kAccent)}},
      {{key(1, 6, "Key Esc", "ESC", "", "End", 1.0f, kModifier), key(1, 7, "Key 1", "1", "!", "1"),
        key(0, 0, "Key 2", "2", "@", "2"), key(0, 1, "Key 3", "3", "#", "3"), key(0, 2, "Key 4", "4", "$", "4"),
        key(0, 3, "Key 5", "5", "%", "5"), key(0, 4, "Key 6", "6", "^", "6"), key(0, 5, "Key 7", "7", "&", "7"),
        key(0, 6, "Key 8", "8", "*", "8"), key(0, 7, "Key 9", "9", "(", "9"), key(3, 0, "Key 0", "0", ")", "0"),
        key(3, 1, "Key -", "-", "_", "-"), key(3, 2, "Key =", "=", "+", "="), key(3, 3, "Key `", "`", "~", "`"),
        key(3, 4, "Key \\", "\\", "|", "\\"), gap(0.5f), key(3, 5, "Key Ins", "INS", "", "Insert", 1.0f, kModifier),
        key(3, 6, "Key PgUp", "PG UP", "", "PageUp", 1.0f, kModifier),
        key(3, 7, "Key Break", "BREAK", "", "Left Alt + B", 1.0f, kModifier)}},
      {{key(4, 0, "Key Tab", "TAB", "", "Tab", 1.5f, kModifier), key(4, 1, "Key Q", "Q", "", "Q"),
        key(4, 2, "Key W", "W", "", "W"), key(4, 3, "Key E", "E", "", "E"), key(4, 4, "Key R", "R", "", "R"),
        key(4, 5, "Key T", "T", "", "T"), key(4, 6, "Key Y", "Y", "", "Y"), key(4, 7, "Key U", "U", "", "U"),
        key(5, 0, "Key I", "I", "", "I"), key(5, 1, "Key O", "O", "", "O"), key(5, 2, "Key P", "P", "", "P"),
        key(5, 3, "Key [", "[", "{", "["), key(5, 4, "Key ]", "]", "}", "]"),
        key(5, 5, "Key Backspace", "←", "", "Backspace", 1.5f, kModifier), gap(0.5f),
        key(5, 6, "Key Del", "DEL", "", "Delete", 1.0f, kModifier),
        key(5, 7, "Key PgDn", "PG DN", "", "PageDown", 1.0f, kModifier),
        key(8, 8, "Key Scroll Lock", "SCROLL LOCK", "", "ScrollLock", 1.0f, kModifier)}},
      {{key(6, 1, "Key Ctrl", "CONTROL", "", "Left Ctrl, Right Ctrl", 1.75f, kShift), key(6, 2, "Key A", "A", "", "A"),
        key(6, 3, "Key S", "S", "", "S"), key(6, 4, "Key D", "D", "", "D"), key(6, 5, "Key F", "F", "", "F"),
        key(6, 6, "Key G", "G", "", "G"), key(6, 7, "Key H", "H", "", "H"), key(7, 0, "Key J", "J", "", "J"),
        key(7, 1, "Key K", "K", "", "K"), key(7, 2, "Key L", "L", "", "L"), key(7, 3, "Key ;", ";", ":", ";"),
        key(7, 4, "Key '", "'", "\"", "'"),
        key(7, 5, "Key Enter", "RETURN", "", "Return, Keypad Enter", 2.25f, kModifier), gap(0.5f),
        key(7, 6, "Key Home", "HOME", "", "Home", 1.0f, kModifier), key(7, 7, "Key Up", "↑", "", "Up", 1.0f, kModifier),
        key(8, 0, "Key End", "END", "", "Left Alt + E", 1.0f, kModifier)}},
      {{key(8, 2, "Key Shift", "SHIFT", "", "Left Shift", 2.25f, kShift), key(8, 3, "Key Z", "Z", "", "Z"),
        key(8, 4, "Key X", "X", "", "X"), key(8, 5, "Key C", "C", "", "C"), key(8, 6, "Key V", "V", "", "V"),
        key(8, 7, "Key B", "B", "", "B"), key(9, 0, "Key N", "N", "", "N"), key(9, 1, "Key M", "M", "", "M"),
        key(9, 2, "Key ,", ",", "<", ","), key(9, 3, "Key .", ".", ">", "."), key(9, 4, "Key /", "/", "?", "/"),
        key(9, 5, "Key Right Shift", "SHIFT", "", "Right Shift", 1.75f, kShift),
        key(9, 6, "Key PrtSc", "PRT SCN", "", "PrintScreen", 1.0f, kModifier), gap(0.5f),
        key(9, 7, "Key Left", "←", "", "Left", 1.0f, kModifier),
        key(10, 0, "Key Down", "↓", "", "Down", 1.0f, kModifier),
        key(10, 1, "Key Right", "→", "", "Right", 1.0f, kModifier)}},
      {{gap(1.75f), key(8, 1, "Key Alt", "ALT", "", "Right Alt", 1.5f, kShift),
        key(10, 2, "Key Space", "", "", "Space", 8.0f),
        key(5, 8, "Key Caps Lock", "CAPS LOCK", "", "CapsLock", 1.5f, kModifier)}}};
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller) : matrix_(controller, rows()) {
  static constexpr std::array<const char*, 6> kContacts{"Up", "Down", "Left", "Right", "Fire", "Fire 2"};
  for (std::size_t i = 0; i < joystick_.size(); ++i) {
    joystick_[i] = controller.add_button(std::string("P1 ") + kContacts[i], "Joystick");
  }
  axes_[0] = controller.add_axis("P1 Mouse Y", {-127, 127, 0}, "Mouse");
  axes_[1] = controller.add_axis("P1 Mouse X", {-127, 127, 0}, "Mouse");
  buttons_[0] = controller.add_button("P1 Mouse Left", "Mouse");
  buttons_[1] = controller.add_button("P1 Mouse Right", "Mouse");
}

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(rows()); }

void Keyboard::reset() { steps_.fill(0); }

void Keyboard::sample(const emu::InputFrame& input) {
  constexpr int kFirstMouseButton = 4;
  matrix_.sample(input);
  int down = 0;
  for (std::size_t i = 0; i < joystick_.size(); ++i) {
    down |= input.pressed(joystick_[i]) ? 1 << i : 0;
  }
  joystick_down_ = static_cast<std::uint8_t>(down);
  down = 0;
  for (std::size_t i = 0; i < buttons_.size(); ++i) {
    down |= input.pressed(buttons_[i]) ? 1 << (i + kFirstMouseButton) : 0;
    steps_[i] = static_cast<std::uint8_t>(steps_[i] + input.axis(axes_[i]));
  }
  buttons_down_ = static_cast<std::uint8_t>(down);
}

std::uint16_t Keyboard::scan(std::uint16_t select, bool take) {
  constexpr int kNoMouse = 0x8000;
  constexpr int kMouseAxis = 0x1000;
  constexpr int kNoJoystick = 0x2000;
  constexpr int kLowSteps = 0x0800;
  unsigned closed = 0;
  for (std::size_t row = 0; row < kRows; ++row) {
    if ((select >> row & 1) == 0) {
      closed |= matrix_.line(row);
    }
  }
  if ((select & kNoMouse) == 0) {
    std::uint8_t& steps = steps_[(select & kMouseAxis) != 0 ? 1 : 0];
    const bool low = (select & kLowSteps) != 0;
    const int nibble = low ? steps & 0x0F : steps >> 4;
    if (take) {
      steps = static_cast<std::uint8_t>(low ? steps & 0xF0 : steps & 0x0F);
    }
    closed |= buttons_down_;
    closed |= static_cast<unsigned>(~nibble & 0x0F);
  }
  if ((select & kNoJoystick) == 0) {
    closed |= joystick_down_;
  }
  return static_cast<std::uint16_t>(~closed & 0x1FFU);
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    archive.sync("joystick_down", joystick_down_);
    archive.sync("buttons_down", buttons_down_);
    archive.sync("vertical", steps_[0]);
    archive.sync("horizontal", steps_[1]);
  });
}

} // namespace vitrine::cores::mindset
