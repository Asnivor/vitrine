// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/concept/concept_kbd.cpp (BSD-3-Clause, AJR), for which key is where in the matrix
// Modifications: written anew as a part of Vitrine's

#include "cores/concept/keyboard.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::corvus {

namespace {

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;
constexpr int kColumns = 8; // of each row of the matrix

} // namespace

// The keys as they lie: the ten function keys over the typing keys, then the cursor keys round HOME and the numeric
// pad. Each has its row and column in the matrix. The function keys are on Alt and a digit on the PC's keyboard, whose
// own function keys are Vitrine's.
const std::vector<MatrixRow>& Keyboard::rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key F1", "F1", "", "", 4, 0, "Alt+1", 1.0f, kModifier},
        {"Key F2", "F2", "", "", 4, 1, "Alt+2", 1.0f, kModifier},
        {"Key F3", "F3", "", "", 4, 2, "Alt+3", 1.0f, kModifier},
        {"Key F4", "F4", "", "", 4, 3, "Alt+4", 1.0f, kModifier},
        {"Key F5", "F5", "", "", 4, 4, "Alt+5", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 1.5f},
        {"Key F6", "F6", "", "", 11, 0, "Alt+6", 1.0f, kModifier},
        {"Key F7", "F7", "", "", 11, 1, "Alt+7", 1.0f, kModifier},
        {"Key F8", "F8", "", "", 11, 2, "Alt+8", 1.0f, kModifier},
        {"Key F9", "F9", "", "", 11, 3, "Alt+9", 1.0f, kModifier},
        {"Key F10", "F10", "", "", 11, 4, "Alt+0", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 1.5f},
        {"Key Blank", "", "", "", 11, 6, "Delete", 1.0f, kModifier},
        {"Key Break", "BREAK", "", "", 11, 7, "Insert", 1.0f, kModifier}},
       0.0f},
      {{{"Key Esc", "ESC", "", "", 7, 0, "Escape", 1.0f, kModifier},
        {"Key 1", "1", "!", "", 7, 1, "1", 1.0f, kPlain},
        {"Key 2", "2", "@", "", 6, 0, "2", 1.0f, kPlain},
        {"Key 3", "3", "#", "", 6, 1, "3", 1.0f, kPlain},
        {"Key 4", "4", "$", "", 5, 0, "4", 1.0f, kPlain},
        {"Key 5", "5", "%", "", 5, 1, "5", 1.0f, kPlain},
        {"Key 6", "6", "^", "", 8, 0, "6", 1.0f, kPlain},
        {"Key 7", "7", "&", "", 8, 1, "7", 1.0f, kPlain},
        {"Key 8", "8", "*", "", 10, 0, "8", 1.0f, kPlain},
        {"Key 9", "9", "(", "", 10, 1, "9", 1.0f, kPlain},
        {"Key 0", "0", ")", "", 3, 0, "0", 1.0f, kPlain},
        {"Key -", "-", "_", "", 3, 3, "-", 1.0f, kPlain},
        {"Key =", "=", "+", "", 2, 0, "=", 1.0f, kPlain},
        {"Key `", "`", "~", "", 3, 5, "`", 1.0f, kPlain},
        {"Key Back Space", "BACK SPACE", "", "", 2, 3, "Backspace", 1.50f, kModifier},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"", "", "", "", -1, 0, "", 1.0f},
        {"Key Up", "↑", "", "", 11, 5, "Up", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 1.0f},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Pad 7", "7", "", "", 1, 2, "Keypad 7", 1.0f, kPlain},
        {"Pad 8", "8", "", "", 1, 5, "Keypad 8", 1.0f, kPlain},
        {"Pad 9", "9", "", "", 0, 2, "Keypad 9", 1.0f, kPlain},
        {"Pad -", "-", "", "", 0, 6, "Keypad -", 1.0f, kPlain}},
       0.0f},
      {{{"Key Tab", "TAB", "", "", 7, 2, "Tab", 1.50f, kModifier},
        {"Key Q", "Q", "", "", 7, 3, "Q", 1.0f, kPlain},
        {"Key W", "W", "", "", 6, 2, "W", 1.0f, kPlain},
        {"Key E", "E", "", "", 6, 3, "E", 1.0f, kPlain},
        {"Key R", "R", "", "", 5, 2, "R", 1.0f, kPlain},
        {"Key T", "T", "", "", 5, 3, "T", 1.0f, kPlain},
        {"Key Y", "Y", "", "", 8, 2, "Y", 1.0f, kPlain},
        {"Key U", "U", "", "", 8, 3, "U", 1.0f, kPlain},
        {"Key I", "I", "", "", 10, 2, "I", 1.0f, kPlain},
        {"Key O", "O", "", "", 10, 3, "O", 1.0f, kPlain},
        {"Key P", "P", "", "", 3, 2, "P", 1.0f, kPlain},
        {"Key [", "[", "{", "", 2, 2, "[", 1.0f, kPlain},
        {"Key ]", "]", "}", "", 2, 5, "]", 1.0f, kPlain},
        {"Key \\", "\\", "|", "", 2, 6, "\\", 1.0f, kPlain},
        {"", "", "", "", -1, 0, "", 1.0f},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key Left", "←", "", "", 1, 0, "Left", 1.0f, kModifier},
        {"Key Home", "HOME", "", "", 0, 3, "Home", 1.0f, kModifier},
        {"Key Right", "→", "", "", 0, 0, "Right", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Pad 4", "4", "", "", 1, 4, "Keypad 4", 1.0f, kPlain},
        {"Pad 5", "5", "", "", 1, 6, "Keypad 5", 1.0f, kPlain},
        {"Pad 6", "6", "", "", 0, 4, "Keypad 6", 1.0f, kPlain},
        {"Pad ,", ",", "", "", 0, 5, "Keypad +", 1.0f, kPlain}},
       0.0f},
      {{{"Key Caps Lock", "CAPS LOCK", "", "", 7, 4, "CapsLock", 1.75f, kModifier},
        {"Key A", "A", "", "", 7, 5, "A", 1.0f, kPlain},
        {"Key S", "S", "", "", 6, 4, "S", 1.0f, kPlain},
        {"Key D", "D", "", "", 6, 5, "D", 1.0f, kPlain},
        {"Key F", "F", "", "", 5, 4, "F", 1.0f, kPlain},
        {"Key G", "G", "", "", 5, 5, "G", 1.0f, kPlain},
        {"Key H", "H", "", "", 8, 4, "H", 1.0f, kPlain},
        {"Key J", "J", "", "", 8, 5, "J", 1.0f, kPlain},
        {"Key K", "K", "", "", 10, 4, "K", 1.0f, kPlain},
        {"Key L", "L", "", "", 10, 5, "L", 1.0f, kPlain},
        {"Key ;", ";", ":", "", 3, 4, ";", 1.0f, kPlain},
        {"Key '", "'", "\"", "", 3, 6, "'", 1.0f, kPlain},
        {"Key Return", "RETURN", "", "", 2, 4, "Return", 2.25f, kModifier},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"", "", "", "", -1, 0, "", 1.0f},
        {"Key Down", "↓", "", "", 1, 3, "Down", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 1.0f},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Pad 1", "1", "", "", 1, 1, "Keypad 1", 1.0f, kPlain},
        {"Pad 2", "2", "", "", 1, 7, "Keypad 2", 1.0f, kPlain},
        {"Pad 3", "3", "", "", 0, 1, "Keypad 3", 1.0f, kPlain},
        {"Pad Enter", "ENTER", "", "", 0, 7, "Keypad Enter", 1.0f, kPlain}},
       0.0f},
      {{{"Key Left Shift", "SHIFT", "", "", 7, 6, "Left Shift", 2.25f, kShift},
        {"Key Z", "Z", "", "", 7, 7, "Z", 1.0f, kPlain},
        {"Key X", "X", "", "", 6, 6, "X", 1.0f, kPlain},
        {"Key C", "C", "", "", 6, 7, "C", 1.0f, kPlain},
        {"Key V", "V", "", "", 5, 6, "V", 1.0f, kPlain},
        {"Key B", "B", "", "", 5, 7, "B", 1.0f, kPlain},
        {"Key N", "N", "", "", 8, 6, "N", 1.0f, kPlain},
        {"Key M", "M", "", "", 8, 7, "M", 1.0f, kPlain},
        {"Key ,", ",", "<", "", 10, 6, ",", 1.0f, kPlain},
        {"Key .", ".", ">", "", 10, 7, ".", 1.0f, kPlain},
        {"Key /", "/", "?", "", 3, 1, "/", 1.0f, kPlain},
        {"Key Right Shift", "SHIFT", "", "", 3, 7, "Right Shift", 2.75f, kShift},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"", "", "", "", -1, 0, "", 3.0f},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Pad 0", "0", "", "", 9, 5, "Keypad 0", 2.0f, kPlain},
        {"Pad 00", "00", "", "", 9, 6, "Numlock", 1.0f, kPlain},
        {"Pad .", ".", "", "", 9, 7, "Keypad .", 1.0f, kPlain}},
       0.0f},
      {{{"Key Ctrl", "CTRL", "", "", 9, 0, "Left Ctrl, Right Ctrl", 1.50f, kShift},
        {"Key Fast", "FAST", "", "", 9, 1, "End", 1.50f, kModifier},
        {"Key Command", "COMMAND", "", "", 9, 2, "PageUp", 1.50f, kModifier},
        {"Key Space", "", "", "", 9, 3, "Space", 7.0f, kPlain},
        {"Key Alt", "ALT", "", "", 9, 4, "PageDown", 1.50f, kModifier}},
       1.0f},
  };
  return kRows;
}

void Keyboard::reset() {
  down_ = {};
  first_ = 0;
  queued_ = 0;
}

void Keyboard::sample(const emu::InputFrame& input) {
  keys_.sample(input);
  for (std::size_t line = 0; line < kLines; ++line) {
    const auto now = static_cast<std::uint8_t>(keys_.line(line) & 0xFF);
    const auto changed = static_cast<std::uint8_t>(now ^ down_[line]);
    for (int column = 0; column < kColumns && changed != 0; ++column) {
      const int mask = 1 << column;
      if ((changed & mask) == 0 || queued_ == kQueueSize) {
        continue; // a key that finds the queue full is seen again in the next frame
      }
      const int code = static_cast<int>(line) * kColumns + column;
      queue_[(first_ + queued_) % kQueueSize] = static_cast<std::uint8_t>((now & mask) != 0 ? code | kDown : code);
      ++queued_;
      down_[line] = static_cast<std::uint8_t>(down_[line] ^ mask);
    }
  }
}

std::optional<std::uint8_t> Keyboard::take() {
  if (queued_ == 0) {
    return std::nullopt;
  }
  const std::uint8_t code = queue_[first_];
  first_ = (first_ + 1) % kQueueSize;
  --queued_;
  return code;
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("concept_keyboard", 1, [&] {
    archive.sync_array("down", std::span(down_));
    archive.sync_array("queue", std::span(queue_));
    archive.sync("first", first_);
    archive.sync("queued", queued_);
  });
}

} // namespace vitrine::cores::corvus
