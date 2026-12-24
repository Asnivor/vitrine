// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The keys' numbers are those of MAME's rmnkbd.cpp (BSD-3-Clause); the rows are the real keyboard's.

#include "cores/nimbus/keyboard.h"

#include <span>

namespace vitrine::cores::nimbus {
namespace {

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

MatrixKey key(int code, const char* control, const char* label, const char* shifted, const char* host,
              float width = 1.0f, std::uint8_t look = kPlain) {
  return {control, label, shifted, "", code / 8, code % 8, host, width, look};
}
MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

// F1 to F12 are the host's own keys, so the function keys have left Alt with a digit.
std::vector<MatrixRow> rows() {
  return {{{key(0x3B, "Key F1", "F1", "", "Left Alt + 1", 1.0f, kModifier),
            key(0x3C, "Key F2", "F2", "", "Left Alt + 2", 1.0f, kModifier), gap(0.5f),
            key(0x01, "Key Esc", "ESC", "", "End", 1.0f, kModifier), key(0x02, "Key 1", "1", "!", "1"),
            key(0x03, "Key 2", "2", "\"", "2"), key(0x04, "Key 3", "3", "£", "3"), key(0x05, "Key 4", "4", "$", "4"),
            key(0x06, "Key 5", "5", "%", "5"), key(0x07, "Key 6", "6", "^", "6"), key(0x08, "Key 7", "7", "&", "7"),
            key(0x09, "Key 8", "8", "*", "8"), key(0x0A, "Key 9", "9", "(", "9"), key(0x0B, "Key 0", "0", ")", "0"),
            key(0x0C, "Key -", "-", "_", "-"), key(0x0D, "Key =", "=", "+", "="),
            key(0x0E, "Key Backspace", "←", "", "Backspace", 2.0f, kModifier),
            key(0x45, "Key Num Lock", "NUM LOCK", "", "Numlock", 2.0f, kModifier),
            key(0x46, "Key Scroll Lock", "SCROLL LOCK", "", "ScrollLock", 2.0f, kModifier)}},
          {{key(0x3D, "Key F3", "F3", "", "Left Alt + 3", 1.0f, kModifier),
            key(0x3E, "Key F4", "F4", "", "Left Alt + 4", 1.0f, kModifier),
            gap(0.5f),
            key(0x0F, "Key Tab", "TAB", "", "Tab", 1.5f, kModifier),
            key(0x10, "Key Q", "Q", "", "Q"),
            key(0x11, "Key W", "W", "", "W"),
            key(0x12, "Key E", "E", "", "E"),
            key(0x13, "Key R", "R", "", "R"),
            key(0x14, "Key T", "T", "", "T"),
            key(0x15, "Key Y", "Y", "", "Y"),
            key(0x16, "Key U", "U", "", "U"),
            key(0x17, "Key I", "I", "", "I"),
            key(0x18, "Key O", "O", "", "O"),
            key(0x19, "Key P", "P", "", "P"),
            key(0x1A, "Key [", "[", "{", "["),
            key(0x1B, "Key ]", "]", "}", "]"),
            gap(1.5f),
            key(0x47, "Keypad 7", "7", "HOME", "Keypad 7, Home"),
            key(0x48, "Keypad 8", "8", "↑", "Keypad 8, Up"),
            key(0x49, "Keypad 9", "9", "PG UP", "Keypad 9, PageUp"),
            key(0x4A, "Keypad -", "-", "", "Keypad -", 1.0f, kModifier)}},
          {{key(0x3F, "Key F5", "F5", "", "Left Alt + 5", 1.0f, kModifier),
            key(0x40, "Key F6", "F6", "", "Left Alt + 6", 1.0f, kModifier),
            gap(0.5f),
            key(0x1D, "Key Ctrl", "CTRL", "", "Left Ctrl, Right Ctrl", 1.75f, kShift),
            key(0x1E, "Key A", "A", "", "A"),
            key(0x1F, "Key S", "S", "", "S"),
            key(0x20, "Key D", "D", "", "D"),
            key(0x21, "Key F", "F", "", "F"),
            key(0x22, "Key G", "G", "", "G"),
            key(0x23, "Key H", "H", "", "H"),
            key(0x24, "Key J", "J", "", "J"),
            key(0x25, "Key K", "K", "", "K"),
            key(0x26, "Key L", "L", "", "L"),
            key(0x27, "Key ;", ";", ":", ";"),
            key(0x28, "Key '", "'", "@", "'"),
            key(0x29, "Key #", "#", "~", "`"),
            key(0x1C, "Key Enter", "ENTER", "", "Return, Keypad Enter", 1.25f, kModifier),
            key(0x4B, "Keypad 4", "4", "←", "Keypad 4, Left"),
            key(0x4C, "Keypad 5", "5", "", "Keypad 5"),
            key(0x4D, "Keypad 6", "6", "→", "Keypad 6, Right"),
            key(0x4E, "Keypad +", "+", "", "Keypad +", 1.0f, kModifier)}},
          {{key(0x41, "Key F7", "F7", "", "Left Alt + 7", 1.0f, kModifier),
            key(0x42, "Key F8", "F8", "", "Left Alt + 8", 1.0f, kModifier),
            gap(0.5f),
            key(0x2A, "Key Shift", "SHIFT", "", "Left Shift", 1.25f, kShift),
            key(0x2B, "Key \\", "\\", "|", "\\"),
            key(0x2C, "Key Z", "Z", "", "Z"),
            key(0x2D, "Key X", "X", "", "X"),
            key(0x2E, "Key C", "C", "", "C"),
            key(0x2F, "Key V", "V", "", "V"),
            key(0x30, "Key B", "B", "", "B"),
            key(0x31, "Key N", "N", "", "N"),
            key(0x32, "Key M", "M", "", "M"),
            key(0x33, "Key ,", ",", "<", ","),
            key(0x34, "Key .", ".", ">", "."),
            key(0x35, "Key /", "/", "?", "/"),
            key(0x36, "Key Right Shift", "SHIFT", "", "Right Shift", 1.75f, kShift),
            key(0x37, "Key PrtSc", "PRTSC", "*", "PrintScreen, Keypad *", 1.0f, kModifier),
            key(0x4F, "Keypad 1", "1", "END", "Keypad 1"),
            key(0x50, "Keypad 2", "2", "↓", "Keypad 2, Down"),
            key(0x51, "Keypad 3", "3", "PG DN", "Keypad 3, PageDown"),
            gap(1.0f)}},
          {{key(0x43, "Key F9", "F9", "", "Left Alt + 9", 1.0f, kModifier),
            key(0x44, "Key F10", "F10", "", "Left Alt + 0", 1.0f, kModifier), gap(0.5f),
            key(0x38, "Key Alt", "ALT", "", "Right Alt", 2.0f, kShift), gap(1.0f),
            key(0x39, "Key Space", "", "", "Space", 9.0f), gap(1.0f),
            key(0x3A, "Key Caps Lock", "CAPS LOCK", "", "CapsLock", 2.0f, kModifier),
            key(0x52, "Keypad 0", "0", "INS", "Keypad 0, Insert", 2.0f),
            key(0x53, "Keypad .", ".", "DEL", "Keypad ., Delete", 2.0f)}}};
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller) : matrix_(controller, rows()) {}

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(rows()); }

void Keyboard::reset() {
  down_.fill(0);
  count_ = 0;
}

void Keyboard::sample(const emu::InputFrame& input) {
  matrix_.sample(input);
  for (std::size_t line = 0; line < kLines; ++line) {
    const auto now = static_cast<std::uint8_t>(matrix_.line(line));
    const int changed = now ^ down_[line];
    for (int bit = 0; bit < 8; ++bit) {
      if ((changed >> bit & 1) != 0) {
        constexpr int kReleased = 0x80;
        const int code = static_cast<int>(line) * 8 + bit;
        send(static_cast<std::uint8_t>((now >> bit & 1) != 0 ? code : code | kReleased));
      }
    }
    down_[line] = now;
  }
}

void Keyboard::send(std::uint8_t code) {
  if (count_ < kQueue) {
    queue_[(first_ + std::size_t{count_}) % kQueue] = code;
    ++count_;
  }
}

std::uint8_t Keyboard::take() {
  const std::uint8_t code = queue_[first_];
  first_ = static_cast<std::uint8_t>((first_ + 1) % kQueue);
  --count_;
  return code;
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    archive.sync_array("down", std::span(down_));
    archive.sync_array("queue", std::span(queue_));
    archive.sync("first", first_);
    archive.sync("count", count_);
  });
}

} // namespace vitrine::cores::nimbus
