// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Angelo Salese, AJR
// Derived from: MAME @ db241df3f0
//               src/mame/heathzenith/z100.cpp (the keyboard's matrix, its 8041A's wiring and the beeper)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/z100/keyboard.h"

namespace vitrine::cores::z100 {
namespace {

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;
constexpr auto kAccent = MatrixKey::kAccent;

constexpr int kFirstLoneColumn = 12; // from here a column is one key, on a pin of its own
constexpr int kColumnBits = 0x0F;

MatrixKey key(int column, int bit, const char* control, const char* label, const char* shifted, const char* host,
              float width = 1.0f, std::uint8_t look = kPlain) {
  return {control, label, shifted, "", column, bit, host, width, look};
}
MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

// F1 to F12 are the host's own keys, so these have left Alt with the number row.
std::vector<MatrixRow> keyboard_rows() {
  return {
      {{key(-1, 0, "Key Reset", "RESET", "", "Right Alt + 0", 1.25f, kModifier),
        key(8, 7, "Key Break", "BREAK", "", "Right Alt + 1", 1.25f, kModifier), gap(0.25f),
        key(4, 7, "Key F0", "F0", "", "Left Alt + `", 1.0f, kAccent),
        key(4, 6, "Key F1", "F1", "", "Left Alt + 1", 1.0f, kAccent),
        key(4, 5, "Key F2", "F2", "", "Left Alt + 2", 1.0f, kAccent),
        key(4, 4, "Key F3", "F3", "", "Left Alt + 3", 1.0f, kAccent),
        key(4, 3, "Key F4", "F4", "", "Left Alt + 4", 1.0f, kAccent),
        key(4, 2, "Key F5", "F5", "", "Left Alt + 5", 1.0f, kAccent),
        key(4, 1, "Key F6", "F6", "", "Left Alt + 6", 1.0f, kAccent),
        key(4, 0, "Key F7", "F7", "", "Left Alt + 7", 1.0f, kAccent),
        key(5, 1, "Key F8", "F8", "", "Left Alt + 8", 1.0f, kAccent),
        key(5, 2, "Key F9", "F9", "", "Left Alt + 9", 1.0f, kAccent),
        key(5, 3, "Key F10", "F10", "", "Left Alt + 0", 1.0f, kAccent),
        key(5, 4, "Key F11", "F11", "", "Left Alt + -", 1.0f, kAccent),
        key(5, 5, "Key F12", "F12", "", "Left Alt + =", 1.0f, kAccent), gap(0.5f),
        key(5, 7, "Key Insert Char", "D CHR", "I CHR", "Insert", 1.0f, kModifier),
        key(5, 6, "Key Insert Line", "DEL LINE", "INS LINE", "Right Alt + 2", 1.0f, kModifier),
        key(7, 3, "Key Up", "↑", "", "Up", 1.0f, kModifier), key(7, 2, "Key Down", "↓", "", "Down", 1.0f, kModifier)}},
      {{key(9, 7, "Key Esc", "ESC", "", "Escape", 1.25f, kModifier), key(10, 7, "Key 1", "1", "!", "1"),
        key(10, 6, "Key 2", "2", "@", "2"), key(10, 5, "Key 3", "3", "#", "3"), key(10, 4, "Key 4", "4", "$", "4"),
        key(10, 3, "Key 5", "5", "%", "5"), key(10, 2, "Key 6", "6", "^", "6"), key(10, 1, "Key 7", "7", "&", "7"),
        key(10, 0, "Key 8", "8", "*", "8"), key(11, 2, "Key 9", "9", "(", "9"), key(11, 3, "Key 0", "0", ")", "0"),
        key(11, 4, "Key -", "-", "_", "-"), key(11, 5, "Key =", "=", "+", "="), key(11, 6, "Key `", "`", "~", "`"),
        key(11, 7, "Key Backspace", "BACK SPACE", "", "Backspace", 1.5f, kModifier), gap(0.5f),
        key(6, 7, "Key Home", "HOME", "", "Home", 1.0f, kModifier),
        key(7, 7, "Key Left", "←", "", "Left", 1.0f, kModifier),
        key(6, 3, "Key Right", "→", "", "Right", 1.0f, kModifier),
        key(8, 6, "Key Help", "HELP", "", "End", 1.0f, kModifier)}},
      {{key(9, 6, "Key Tab", "TAB", "", "Tab", 1.75f, kModifier), key(1, 7, "Key Q", "Q", "", "Q"),
        key(1, 6, "Key W", "W", "", "W"), key(1, 5, "Key E", "E", "", "E"), key(1, 4, "Key R", "R", "", "R"),
        key(1, 3, "Key T", "T", "", "T"), key(1, 2, "Key Y", "Y", "", "Y"), key(1, 1, "Key U", "U", "", "U"),
        key(1, 0, "Key I", "I", "", "I"), key(3, 1, "Key O", "O", "", "O"), key(3, 2, "Key P", "P", "", "P"),
        key(11, 1, "Key [", "[", "{", "["), key(11, 0, "Key ]", "]", "}", "]"),
        key(8, 3, "Key \\", "\\", "|", "\\"), key(8, 2, "Key Delete", "DELETE", "", "Delete", 1.0f, kModifier),
        gap(0.5f), key(6, 6, "Keypad 7", "7", "", "Keypad 7"), key(7, 6, "Keypad 8", "8", "", "Keypad 8"),
        key(6, 2, "Keypad 9", "9", "", "Keypad 9"), key(7, 1, "Keypad -", "-", "", "Keypad -", 1.0f, kModifier)}},
      {{key(-1, 0, "Key Control", "CTRL", "", "Left Ctrl, Right Ctrl", 1.0f, kShift),
        key(14, 0, "Key Caps Lock", "CAPS LOCK", "", "CapsLock", 1.0f, kModifier), key(0, 7, "Key A", "A", "", "A"),
        key(0, 6, "Key S", "S", "", "S"), key(0, 5, "Key D", "D", "", "D"), key(0, 4, "Key F", "F", "", "F"),
        key(0, 3, "Key G", "G", "", "G"), key(0, 2, "Key H", "H", "", "H"), key(0, 1, "Key J", "J", "", "J"),
        key(0, 0, "Key K", "K", "", "K"), key(2, 0, "Key L", "L", "", "L"), key(9, 1, "Key ;", ";", ":", ";"),
        key(9, 0, "Key '", "'", "\"", "'"), key(9, 4, "Key Enter", "RETURN", "", "Return", 2.75f, kModifier),
        gap(0.5f), key(6, 5, "Keypad 4", "4", "", "Keypad 4"), key(7, 5, "Keypad 5", "5", "", "Keypad 5"),
        key(6, 1, "Keypad 6", "6", "", "Keypad 6"), gap(1.0f)}},
      {{key(15, 0, "Key Fast Repeat", "FAST REPEAT", "", "Right Alt + 3", 1.0f, kModifier),
        key(12, 0, "Key Shift", "SHIFT", "", "Left Shift", 1.5f, kShift), key(2, 7, "Key Z", "Z", "", "Z"),
        key(2, 6, "Key X", "X", "", "X"), key(2, 5, "Key C", "C", "", "C"), key(2, 4, "Key V", "V", "", "V"),
        key(2, 3, "Key B", "B", "", "B"), key(2, 2, "Key N", "N", "", "N"), key(2, 1, "Key M", "M", "", "M"),
        key(9, 5, "Key ,", ",", "<", ","), key(9, 2, "Key .", ".", ">", "."), key(9, 3, "Key /", "/", "?", "/"),
        key(13, 0, "Key Right Shift", "SHIFT", "", "Right Shift", 1.5f, kShift),
        key(8, 4, "Key Line Feed", "LINE FEED", "", "Right Alt + 4", 1.75f, kModifier), gap(0.5f),
        key(6, 4, "Keypad 1", "1", "", "Keypad 1"), key(7, 4, "Keypad 2", "2", "", "Keypad 2"),
        key(6, 0, "Keypad 3", "3", "", "Keypad 3"),
        key(7, 0, "Keypad Enter", "ENTER", "", "Keypad Enter", 1.0f, kModifier)}},
      {{gap(3.5f), key(8, 5, "Key Space", "", "", "Space", 9.0f), gap(3.75f),
        key(8, 1, "Keypad 0", "0", "", "Keypad 0", 2.0f), key(8, 0, "Keypad .", ".", "", "Keypad .")}},
  };
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller, std::span<const std::uint8_t> program)
    : matrix_(controller, keyboard_rows()), control_(matrix_.key_index("Key Control")),
      reset_(matrix_.key_index("Key Reset")),
      processor_(Link{this}, program, 64, devices::Mcs48<Link>::Variant::Upi41) {}

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(keyboard_rows()); }

void Keyboard::reset() {
  port2_ = 0xFF;
  click_until_ = 0;
  bell_until_ = 0;
  processor_.reset();
}

bool Keyboard::sample(const emu::InputFrame& input) {
  matrix_.sample(input);
  const bool down = matrix_.pressed(control_) && matrix_.pressed(reset_);
  const bool pressed = down && !reset_down_;
  reset_down_ = down;
  return pressed;
}

void Keyboard::run_to(std::int64_t clock) {
  constexpr int kCycleHalfClocks = 25; // 15 clocks at 6 MHz
  clock_ = clock;
  while (half_clocks_ < clock * 2) {
    half_clocks_ += std::int64_t{processor_.step()} * kCycleHalfClocks;
  }
}

bool Keyboard::take_scanned() {
  const bool scanned = scanned_;
  scanned_ = false;
  return scanned;
}

// A key that is down pulls its row low.
std::uint8_t Keyboard::rows() {
  scanned_ = true;
  const int column = port2_ & kColumnBits;
  const std::uint32_t down = column < kFirstLoneColumn ? matrix_.line(static_cast<std::size_t>(column)) : 0;
  return static_cast<std::uint8_t>(~down & 0xFF);
}

bool Keyboard::lone_key_up() const {
  const int column = port2_ & kColumnBits;
  return column < kFirstLoneColumn || matrix_.line(static_cast<std::size_t>(column)) == 0;
}

// Two one-shots switch an oscillator on.
void Keyboard::port_out(int port, std::uint8_t value) {
  if (port != 2) {
    return;
  }
  constexpr int kClickLine = 0x80;
  constexpr int kBellLines = 0x82;
  constexpr std::int64_t kClickClocks = 21'100;  // 150K and 0.1 uF: 4.2 ms
  constexpr std::int64_t kBellClocks = 679'700; // 220K and 2.2 uF: 136 ms
  if ((value & kClickLine) != 0 && (port2_ & kClickLine) == 0) {
    click_until_ = clock_ + kClickClocks;
  }
  if ((value & kBellLines) != 0 && (port2_ & kBellLines) == 0) {
    bell_until_ = clock_ + kBellClocks;
  }
  port2_ = value;
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("z100_keyboard", 1, [&] {
    processor_.sync_state(archive);
    archive.sync("clock", clock_);
    archive.sync("half_clocks", half_clocks_);
    archive.sync("click_until", click_until_);
    archive.sync("bell_until", bell_until_);
    archive.sync("port2", port2_);
    archive.sync("scanned", scanned_);
    archive.sync("reset_down", reset_down_);
  });
}

} // namespace vitrine::cores::z100
