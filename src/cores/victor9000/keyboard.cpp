// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/mame/act/victor9k_kb.cpp (the matrix and the 8021's wiring)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/victor9000/keyboard.h"

namespace vitrine::cores::victor9000 {
namespace {

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;
constexpr auto kAccent = MatrixKey::kAccent;

constexpr int kRamBytes = 64;
constexpr int kLastRow = 12;

MatrixKey key(int row, int bit, const char* control, const char* label, const char* shifted, const char* host,
              float width = 1.0f, std::uint8_t look = kPlain) {
  return {control, label, shifted, "", row, bit, host, width, look};
}
MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

// F1 to F12 are the host's own keys, so the ten at the top, which have only their numbers, have left Alt with a digit.
std::vector<MatrixRow> rows() {
  return {
      {{gap(1.25f), key(12, 4, "Key F1", "1", "", "Left Alt + 1", 1.5f, kAccent),
        key(12, 3, "Key F2", "2", "", "Left Alt + 2", 1.5f, kAccent),
        key(12, 2, "Key F3", "3", "", "Left Alt + 3", 1.5f, kAccent),
        key(12, 1, "Key F4", "4", "", "Left Alt + 4", 1.5f, kAccent),
        key(12, 0, "Key F5", "5", "", "Left Alt + 5", 1.5f, kAccent),
        key(10, 7, "Key F6", "6", "", "Left Alt + 6", 1.5f, kAccent),
        key(10, 6, "Key F7", "7", "", "Left Alt + 7", 1.5f, kAccent),
        key(12, 5, "Key F8", "8", "", "Left Alt + 8", 1.5f, kAccent),
        key(10, 3, "Key F9", "9", "", "Left Alt + 9", 1.5f, kAccent),
        key(10, 1, "Key F10", "10", "", "Left Alt + 0", 1.5f, kAccent)}},
      {{key(0, 0, "Key Home", "CLR HOME", "", "Home", 1.25f, kModifier),
        key(0, 1, "Key Degree", "±", "°", "Left Alt + `"), key(1, 0, "Key 1", "1", "!", "1"),
        key(1, 1, "Key 2", "2", "@", "2"), key(2, 0, "Key 3", "3", "#", "3"), key(2, 1, "Key 4", "4", "$", "4"),
        key(3, 0, "Key 5", "5", "%", "5"), key(3, 1, "Key 6", "6", "¢", "6"), key(4, 0, "Key 7", "7", "&", "7"),
        key(4, 1, "Key 8", "8", "*", "8"), key(5, 0, "Key 9", "9", "(", "9"), key(5, 1, "Key 0", "0", ")", "0"),
        key(6, 0, "Key -", "-", "_", "-"), key(6, 1, "Key =", "=", "+", "="),
        key(7, 0, "Key Backspace", "BACK SPACE", "", "Backspace", 1.5f, kModifier), gap(0.25f),
        key(7, 1, "Key Insert", "INS", "", "Insert", 1.0f, kModifier),
        key(8, 0, "Key Delete", "DEL", "", "Delete", 1.0f, kModifier), gap(0.25f),
        key(8, 1, "Keypad =", "=", "", "NumLock", 1.0f, kModifier),
        key(9, 0, "Keypad %", "%", "", "Left Alt + -", 1.0f, kModifier),
        key(9, 1, "Keypad /", "÷", "", "Keypad /", 1.0f, kModifier),
        key(10, 0, "Keypad *", "×", "", "Keypad *", 1.0f, kModifier)}},
      {{key(0, 2, "Key Scroll", "SCRL", "", "ScrollLock", 1.0f, kModifier),
        key(0, 3, "Key Tab", "TAB", "", "Tab", 1.5f, kModifier), key(1, 2, "Key Q", "Q", "", "Q"),
        key(1, 3, "Key W", "W", "", "W"), key(2, 2, "Key E", "E", "", "E"), key(2, 3, "Key R", "R", "", "R"),
        key(3, 2, "Key T", "T", "", "T"), key(3, 3, "Key Y", "Y", "", "Y"), key(4, 2, "Key U", "U", "", "U"),
        key(4, 3, "Key I", "I", "", "I"), key(5, 2, "Key O", "O", "", "O"), key(5, 3, "Key P", "P", "", "P"),
        key(6, 2, "Key Half", "½", "¼", "["), key(6, 3, "Key ]", "]", "[", "]"), gap(1.25f), gap(0.25f),
        key(7, 3, "Key Erase", "ERASE EOL", "", "End", 1.0f, kModifier),
        key(8, 2, "Key Request", "REQ CAN", "", "\\", 1.0f, kModifier), gap(0.25f),
        key(8, 3, "Keypad 7", "7", "", "Keypad 7"), key(9, 2, "Keypad 8", "8", "", "Keypad 8"),
        key(9, 3, "Keypad 9", "9", "", "Keypad 9"), key(10, 2, "Keypad -", "-", "", "Keypad -", 1.0f, kModifier)}},
      {{key(0, 4, "Key Esc", "RVS ESC", "", "`", 1.0f, kModifier),
        key(0, 5, "Key Lock", "LOCK", "", "CapsLock", 1.75f, kModifier), key(1, 4, "Key A", "A", "", "A"),
        key(1, 5, "Key S", "S", "", "S"), key(2, 4, "Key D", "D", "", "D"), key(2, 5, "Key F", "F", "", "F"),
        key(3, 4, "Key G", "G", "", "G"), key(3, 5, "Key H", "H", "", "H"), key(4, 4, "Key J", "J", "", "J"),
        key(4, 5, "Key K", "K", "", "K"), key(5, 4, "Key L", "L", "", "L"), key(5, 5, "Key ;", ";", ":", ";"),
        key(6, 4, "Key '", "'", "\"", "'"), key(7, 4, "Key Enter", "RETURN", "", "Return", 2.0f, kModifier), gap(0.25f),
        key(7, 5, "Key Word Left", "WORD ←", "", "PageUp", 1.0f, kModifier),
        key(8, 4, "Key Word Right", "WORD →", "", "PageDown", 1.0f, kModifier), gap(0.25f),
        key(8, 5, "Keypad 4", "4", "", "Keypad 4"), key(9, 4, "Keypad 5", "5", "", "Keypad 5"),
        key(9, 5, "Keypad 6", "6", "", "Keypad 6"), key(10, 4, "Keypad +", "+", "", "Keypad +", 1.0f, kModifier)}},
      {{key(0, 6, "Key Underline", "UNDL", "", "PrintScreen", 1.0f, kModifier),
        key(0, 7, "Key Shift", "SHIFT", "", "Left Shift", 2.25f, kShift), key(1, 7, "Key Z", "Z", "", "Z"),
        key(2, 6, "Key X", "X", "", "X"), key(2, 7, "Key C", "C", "", "C"), key(3, 6, "Key V", "V", "", "V"),
        key(3, 7, "Key B", "B", "", "B"), key(4, 6, "Key N", "N", "", "N"), key(4, 7, "Key M", "M", "", "M"),
        key(5, 6, "Key ,", ",", "", ","), key(5, 7, "Key .", ".", "", "."), key(6, 6, "Key /", "/", "?", "/"),
        key(6, 7, "Key Right Shift", "SHIFT", "", "Right Shift", 2.5f, kShift), gap(0.25f),
        key(7, 6, "Key Up", "↑", "", "Up", 1.0f, kModifier), key(7, 7, "Key Down", "↓", "", "Down", 1.0f, kModifier),
        gap(0.25f), key(8, 6, "Keypad 1", "1", "", "Keypad 1"), key(8, 7, "Keypad 2", "2", "", "Keypad 2"),
        key(9, 6, "Keypad 3", "3", "", "Keypad 3"),
        key(9, 7, "Keypad Enter", "ENTER", "", "Keypad Enter", 1.0f, kModifier)}},
      {{key(12, 6, "Key Repeat", "RPT", "", "Left Ctrl", 1.5f, kShift),
        key(12, 7, "Key Alt", "ALT", "", "Right Alt", 1.5f, kShift), key(11, 7, "Key Space", "", "", "Space", 9.0f),
        key(11, 6, "Key Pause", "PAUSE CONT", "", "Right Ctrl", 3.75f, kModifier), gap(0.25f),
        key(11, 5, "Key Left", "←", "", "Left", 1.0f, kModifier),
        key(11, 4, "Key Right", "→", "", "Right", 1.0f, kModifier), gap(0.25f),
        key(11, 3, "Keypad 0", "0", "", "Keypad 0"), key(11, 2, "Keypad 00", "00", "", "Left Alt + ="),
        key(11, 1, "Keypad .", ".", "", "Keypad .")}}};
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller, std::span<const std::uint8_t> program)
    : matrix_(controller, rows()), processor_(Link{this}, program, kRamBytes) {}

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(rows()); }

void Keyboard::reset() {
  time_ = 0;
  row_ = 0;
  last_row_ = false;
  processor_.reset();
}

void Keyboard::tick() {
  constexpr int kMicrosecond = 1000;
  constexpr int kCycle = 8381; // 30 clocks at 3.579545 MHz
  time_ -= kMicrosecond;
  while (time_ < 0) {
    time_ += processor_.step() * kCycle;
  }
}

// A key that is down pulls its column low.
std::uint8_t Keyboard::columns() const {
  std::uint32_t down = row_ < kLastRow ? matrix_.line(row_) : 0;
  if (last_row_) {
    down |= matrix_.line(kLastRow);
  }
  return static_cast<std::uint8_t>(~down & 0xFF);
}

void Keyboard::port_out(int port, std::uint8_t value) {
  if (port == 1) {
    port1_ = value;
    return;
  }
  constexpr int kStrobe = 0x01;
  constexpr int kLastRowLine = 0x04;
  port2_ = value;
  if ((value & kStrobe) == 0) {
    row_ = port1_ & 15;
    last_row_ = (value & kLastRowLine) == 0;
  }
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("victor_keyboard", 1, [&] {
    processor_.sync_state(archive);
    archive.sync("time", time_);
    archive.sync("port1", port1_);
    archive.sync("port2", port2_);
    archive.sync("row", row_);
    archive.sync("last_row", last_row_);
    archive.sync("acknowledge", acknowledge_);
  });
}

} // namespace vitrine::cores::victor9000
