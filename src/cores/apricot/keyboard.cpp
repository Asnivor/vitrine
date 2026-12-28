// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Dirk Best
// Derived from: MAME @ db241df3f0 src/devices/bus/apricot/keyboard/hle.cpp (the key numbers and the commands)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/apricot/keyboard.h"

#include <algorithm>
#include <span>

namespace vitrine::cores::apricot {
namespace {

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;
constexpr auto kAccent = MatrixKey::kAccent;

constexpr int kReleased = 0x80;
constexpr int kLastClockDigit = 12; // the tens of years
constexpr int kMouseMost = 127;

MatrixKey key(int code, const char* control, const char* label, const char* shifted, const char* host,
              float width = 1.0f, std::uint8_t look = kPlain) {
  return {control, label, shifted, "", code / 8, code % 8, host, width, look};
}
MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

} // namespace

// F1 to F12 are the host's own keys, so the six under the display, which do what its words say, have left Alt with a
// digit, and those beside it right Alt.
std::vector<MatrixRow> keyboard_rows() {
  return {
      {{key(0x01, "Key Help", "HELP", "", "Right Alt + 1", 1.5f, kModifier),
        key(0x02, "Key Undo", "UNDO", "", "Right Alt + 2", 1.5f, kModifier),
        key(0x03, "Key Repeat", "REPEAT", "", "Right Alt + 3", 1.5f, kModifier),
        key(0x04, "Key Calc", "CALC", "", "Right Alt + 4", 1.5f, kModifier),
        key(0x05, "Key Print", "PRINT", "", "PrintScreen", 1.5f, kModifier),
        key(0x06, "Key Intr", "INTR", "", "Right Alt + 5", 1.5f, kModifier),
        key(0x07, "Key Menu", "MENU", "", "Right Alt + 6", 1.5f, kModifier),
        key(0x08, "Key Finish", "FINISH", "", "Right Alt + 7", 1.5f, kModifier), gap(0.5f),
        key(0x09, "Key F1", "F1", "", "Left Alt + 1", 1.0f, kAccent),
        key(0x0A, "Key F2", "F2", "", "Left Alt + 2", 1.0f, kAccent),
        key(0x0B, "Key F3", "F3", "", "Left Alt + 3", 1.0f, kAccent),
        key(0x0C, "Key F4", "F4", "", "Left Alt + 4", 1.0f, kAccent),
        key(0x0D, "Key F5", "F5", "", "Left Alt + 5", 1.0f, kAccent),
        key(0x0E, "Key F6", "F6", "", "Left Alt + 6", 1.0f, kAccent)}},
      {{key(0x0F, "Key \\", "\\", "^", "\\"), key(0x10, "Key 1", "1", "!", "1"), key(0x11, "Key 2", "2", "@", "2"),
        key(0x12, "Key 3", "3", "#", "3"), key(0x13, "Key 4", "4", "£", "4"), key(0x14, "Key 5", "5", "%", "5"),
        key(0x15, "Key 6", "6", "$", "6"), key(0x16, "Key 7", "7", "&", "7"), key(0x17, "Key 8", "8", "*", "8"),
        key(0x18, "Key 9", "9", "(", "9"), key(0x19, "Key 0", "0", ")", "0"), key(0x1A, "Key -", "-", "_", "-"),
        key(0x1B, "Key =", "=", "+", "="), key(0x1C, "Key Backspace", "←", "", "Backspace", 2.0f, kModifier),
        gap(1.0f), key(0x1D, "Keypad %", "%", "", "Right Alt + 0", 1.0f, kModifier),
        key(0x1E, "Keypad *", "*", "", "Keypad *", 1.0f, kModifier),
        key(0x1F, "Keypad /", "/", "", "Keypad /", 1.0f, kModifier),
        key(0x20, "Keypad -", "-", "", "Keypad -", 1.0f, kModifier),
        key(0x21, "Keypad +", "+", "", "Keypad +", 1.0f, kModifier)}},
      {{key(0x22, "Key Tab", "TAB", "", "Tab", 1.5f, kModifier),
        key(0x23, "Key Q", "Q", "", "Q"),
        key(0x24, "Key W", "W", "", "W"),
        key(0x25, "Key E", "E", "", "E"),
        key(0x26, "Key R", "R", "", "R"),
        key(0x27, "Key T", "T", "", "T"),
        key(0x28, "Key Y", "Y", "", "Y"),
        key(0x29, "Key U", "U", "", "U"),
        key(0x2A, "Key I", "I", "", "I"),
        key(0x2B, "Key O", "O", "", "O"),
        key(0x2C, "Key P", "P", "", "P"),
        key(0x2D, "Key [", "[", "{", "["),
        key(0x2E, "Key ]", "]", "}", "]"),
        gap(0.5f),
        key(0x2F, "Key Home", "HOME", "", "Home", 1.0f, kModifier),
        key(0x30, "Key Clear", "CLEAR", "", "End", 1.0f, kModifier),
        gap(1.0f),
        key(0x31, "Keypad 7", "7", "", "Keypad 7"),
        key(0x32, "Keypad 8", "8", "", "Keypad 8"),
        key(0x33, "Keypad 9", "9", "", "Keypad 9")}},
      {{key(0x34, "Key Caps Lock", "CAPS LOCK", "", "CapsLock", 1.75f, kModifier),
        key(0x35, "Key A", "A", "", "A"),
        key(0x36, "Key S", "S", "", "S"),
        key(0x37, "Key D", "D", "", "D"),
        key(0x38, "Key F", "F", "", "F"),
        key(0x39, "Key G", "G", "", "G"),
        key(0x3A, "Key H", "H", "", "H"),
        key(0x3B, "Key J", "J", "", "J"),
        key(0x3C, "Key K", "K", "", "K"),
        key(0x3D, "Key L", "L", "", "L"),
        key(0x3E, "Key ;", ";", ":", ";"),
        key(0x3F, "Key '", "'", "\"", "'"),
        key(0x40, "Key Enter", "ENTER", "", "Return", 1.25f, kModifier),
        key(0x41, "Key Insert", "INS CHAR", "", "Insert", 1.0f, kModifier),
        key(0x42, "Key Delete", "DEL CHAR", "", "Delete", 1.0f, kModifier),
        gap(1.0f),
        key(0x43, "Keypad 4", "4", "", "Keypad 4"),
        key(0x44, "Keypad 5", "5", "", "Keypad 5"),
        key(0x45, "Keypad 6", "6", "", "Keypad 6")}},
      {{key(0x46, "Key Shift", "SHIFT", "", "Left Shift", 2.25f, kShift),
        key(0x47, "Key Z", "Z", "", "Z"),
        key(0x48, "Key X", "X", "", "X"),
        key(0x49, "Key C", "C", "", "C"),
        key(0x4A, "Key V", "V", "", "V"),
        key(0x4B, "Key B", "B", "", "B"),
        key(0x4C, "Key N", "N", "", "N"),
        key(0x4D, "Key M", "M", "", "M"),
        key(0x4E, "Key ,", ",", "<", ","),
        key(0x4F, "Key .", ".", ">", "."),
        key(0x50, "Key /", "/", "?", "/"),
        key(0x51, "Key Right Shift", "SHIFT", "", "Right Shift", 1.75f, kShift),
        key(0x52, "Key Up", "↑", "", "Up", 1.0f, kModifier),
        key(0x53, "Key Scroll", "SCROLL", "", "ScrollLock", 1.0f, kModifier),
        gap(1.0f),
        key(0x54, "Keypad 1", "1", "", "Keypad 1"),
        key(0x55, "Keypad 2", "2", "", "Keypad 2"),
        key(0x56, "Keypad 3", "3", "", "Keypad 3")}},
      {{key(0x57, "Key Esc", "ESC", "", "`", 1.5f, kModifier),
        key(0x58, "Key Control", "CONTROL", "", "Left Ctrl, Right Ctrl", 1.75f, kShift),
        key(0x59, "Key Space", "", "", "Space", 8.0f),
        key(0x5A, "Key Stop", "STOP", "", "PageDown", 1.0f, kModifier), gap(0.75f),
        key(0x5B, "Key Left", "←", "", "Left", 1.0f, kModifier),
        key(0x5C, "Key Down", "↓", "", "Down", 1.0f, kModifier),
        key(0x5D, "Key Right", "→", "", "Right", 1.0f, kModifier), gap(1.0f), key(0x5E, "Keypad 0", "0", "", "Keypad 0"),
        key(0x5F, "Keypad .", ".", "", "Keypad ."),
        key(0x60, "Keypad Enter", "ENTER", "", "Keypad Enter", 1.0f, kModifier)}}};
}

Keyboard::Keyboard(emu::ControllerDefinition& controller)
    : matrix_(controller, keyboard_rows()), mouse_left_(controller.add_button("Mouse Left", "Mouse")),
      mouse_right_(controller.add_button("Mouse Right", "Mouse")),
      mouse_x_(controller.add_axis("Mouse X", {-kMouseMost, kMouseMost, 0}, "Mouse")),
      mouse_y_(controller.add_axis("Mouse Y", {-kMouseMost, kMouseMost, 0}, "Mouse")) {}

std::map<std::string, std::string> Keyboard::bindings() {
  auto bindings = MatrixKeyboard::bindings(keyboard_rows());
  bindings["Mouse Left"] = "Mouse Left";
  bindings["Mouse Right"] = "Mouse Right";
  return bindings;
}

void Keyboard::power_on() {
  static_cast<void>(clock_.start("1985-01-02 09:00:00"));
  reset();
}

void Keyboard::reset() {
  down_.fill(0);
  count_ = 0;
  clock_digit_ = -1;
  mouse_on_ = false;
  mouse_buttons_ = 0;
}

void Keyboard::sample(const emu::InputFrame& input) {
  matrix_.sample(input);
  for (std::size_t line = 0; line < kLines; ++line) {
    const auto now = static_cast<std::uint8_t>(matrix_.line(line));
    const int changed = now ^ down_[line];
    for (int bit = 0; bit < 8; ++bit) {
      if ((changed >> bit & 1) != 0) {
        const int code = static_cast<int>(line) * 8 + bit;
        send((now >> bit & 1) != 0 ? code : code | kReleased);
      }
    }
    down_[line] = now;
  }
  if (mouse_on_) {
    sample_mouse(input);
  }
}

// A packet when something has changed: the buttons, then how far it moved down and right.
void Keyboard::sample_mouse(const emu::InputFrame& input) {
  constexpr int kMouseHeader = 0xEF;
  constexpr int kMouseData = 0x70;
  const auto buttons =
      static_cast<std::uint8_t>((input.pressed(mouse_right_) ? 1 : 0) | (input.pressed(mouse_left_) ? 2 : 0));
  const int right = std::clamp(static_cast<int>(input.axis(mouse_x_)), -kMouseMost, kMouseMost);
  const int down = std::clamp(static_cast<int>(input.axis(mouse_y_)), -kMouseMost, kMouseMost);
  if (buttons == mouse_buttons_ && right == 0 && down == 0) {
    return;
  }
  mouse_buttons_ = buttons;
  send(kMouseHeader);
  send(kMouseData | buttons);
  send(kMouseData | (down >> 4 & 15));
  send(kMouseData | (down & 15));
  send(kMouseData | (right >> 4 & 15));
  send(kMouseData | (right & 15));
}

void Keyboard::receive(std::uint8_t value) {
  constexpr int kDigit = 0xF0;
  constexpr int kReadClock = 0xE1;
  constexpr int kSetClock = 0xE4;
  constexpr int kMouseOn = 0xE5;
  constexpr int kMouseOff = 0xE6;
  constexpr int kReset = 0xE8;
  constexpr int kClockHeader = 0xED;
  constexpr int kPassed = 0xFB;

  if ((value & kDigit) == kDigit) {
    if (clock_digit_ >= 0) {
      clock_.write_address(static_cast<std::uint8_t>(clock_digit_));
      clock_.write(value & 15);
      --clock_digit_;
    }
    return;
  }
  switch (value) {
  case kReadClock:
    count_ = 0; // nothing may come between its digits
    send(kClockHeader);
    for (int digit = kLastClockDigit; digit >= 0; --digit) {
      clock_.write_address(static_cast<std::uint8_t>(digit));
      send(kDigit | clock_.read());
    }
    break;
  case kSetClock:
    clock_digit_ = kLastClockDigit;
    break;
  case kMouseOn:
    mouse_on_ = true;
    break;
  case kMouseOff:
    mouse_on_ = false;
    break;
  case kReset:
    send(kPassed);
    break;
  default: // for the display
    break;
  }
}

void Keyboard::send(int value) {
  if (count_ < kQueue) {
    queue_[(first_ + std::size_t{count_}) % kQueue] = static_cast<std::uint8_t>(value);
    ++count_;
  }
}

std::uint8_t Keyboard::take() {
  const std::uint8_t value = queue_[first_];
  first_ = static_cast<std::uint8_t>((first_ + 1) % kQueue);
  --count_;
  return value;
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    archive.sync_array("down", std::span(down_));
    archive.sync_array("queue", std::span(queue_));
    archive.sync("first", first_);
    archive.sync("count", count_);
    archive.sync("clock_digit", clock_digit_);
    archive.sync("mouse_on", mouse_on_);
    archive.sync("mouse_buttons", mouse_buttons_);
    clock_.sync_state(archive);
  });
}

} // namespace vitrine::cores::apricot
